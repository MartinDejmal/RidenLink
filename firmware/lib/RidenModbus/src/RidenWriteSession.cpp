#include "RidenWriteSession.h"

#include <string.h>

namespace riden {
namespace {

bool supported(const Snapshot& snapshot) {
    return snapshot.model == 60062 && snapshot.serial != 0 &&
           snapshot.firmwareVersion == 142 && snapshot.protocolVersion == 8 &&
           snapshot.firmwareExtension == 0x7001;
}

bool sameControlState(const Snapshot& a, const Snapshot& b) {
    return supported(a) && supported(b) && a.serial == b.serial &&
           a.setVoltageMv == b.setVoltageMv && a.setCurrentMa == b.setCurrentMa &&
           a.outputEnabled == b.outputEnabled && a.protectionState == b.protectionState &&
           a.ovpMv == b.ovpMv && a.ocpMa == b.ocpMa && a.oppMw == b.oppMw &&
           a.orpRaw == b.orpRaw && a.uvpMv == b.uvpMv && a.ucpMa == b.ucpMa &&
           a.ucptRaw == b.ucptRaw;
}

} // namespace

namespace {
constexpr uint32_t TimeoutMs = 250;
constexpr uint32_t QuietMs = 5;
constexpr unsigned MaxIterations = 100000;

bool registerEnabled(uint16_t reg, uint16_t value) {
#if defined(RIDEN_WRITE_TEST) || defined(RIDEN_WRITE_SETPOINTS)
    if (reg == 8) return value <= 6000;
    if (reg == 9) return value <= 6000;
#endif
#if defined(RIDEN_WRITE_TEST) || defined(RIDEN_WRITE_OUTPUT)
#if defined(RIDEN_WRITE_TEST) || defined(RIDEN_WRITE_SETPOINTS)
    if (reg == 18) return value <= 1;
#else
    if (reg == 18) return value == 0;
#endif
#endif
#if defined(RIDEN_WRITE_SETTINGS)
    if (reg == 48) return value >= 2000 && value <= 2099;
    if (reg == 49) return value >= 1 && value <= 12;
    if (reg == 50) return value >= 1 && value <= 31;
    if (reg == 51) return value <= 23;
    if (reg == 52 || reg == 53) return value <= 59;
    if (reg == 590) return value <= 4;
    if (reg == 660 || reg == 720) return value <= 1;
    if (reg == 661) return value <= 5;
    if (reg == 889) return value == 0x5A11 || value == 0x5A22 || value == 0x5A44;
    if (reg >= 922 && reg <= 979) {
        const uint16_t offset = (reg - 920) % 6;
        if (offset <= 3) return value <= (offset == 0 ? 6000 : offset == 1 ? 6100 : 6200) && (offset < 2 || value != 0);
        // 360 W = 36000 raw, entirely contained in the low word.
        return offset == 4 ? value == 0 : value <= 36000;
    }
#endif
    (void)reg;
    (void)value;
    return false;
}
}

bool allowedWriteRequest(const uint8_t* bytes, size_t size) {
    if (!bytes || size != 8 || bytes[0] < 1 || bytes[0] > 247 || bytes[1] != 6)
        return false;
    return registerEnabled((uint16_t(bytes[2]) << 8) | bytes[3], (uint16_t(bytes[4]) << 8) | bytes[5]) &&
           crc16(bytes, 6) == (uint16_t(bytes[7]) << 8 | bytes[6]);
}

WriteSession::WriteSession(Transport& transport, uint32_t (*millisFn)(), void (*yieldFn)(), uint8_t address)
    : transport_(transport), millisFn_(millisFn), yieldFn_(yieldFn), address_(address),
      lastReadError_(Error::None), failedRegister_(0) {}

#ifdef RIDEN_WRITE_TEST
WriteSession::WriteSession(SimulatorTransport& simulator, uint8_t address)
    : WriteSession(simulator, nullptr, nullptr, address) {
    simulator_ = &simulator;
}
#endif

uint32_t WriteSession::now() const {
#ifdef RIDEN_WRITE_TEST
    if (simulator_) return simulatedMs_;
#endif
    return millisFn_ ? millisFn_() : 0;
}

void WriteSession::wait() {
#ifdef RIDEN_WRITE_TEST
    if (simulator_) {
        simulator_->advance(++simulatedMs_);
        return;
    }
#endif
    if (yieldFn_) yieldFn_();
}

bool WriteSession::drain(uint32_t minimumMs) {
    const uint32_t start = now();
    uint32_t lastActivity = start;
    for (unsigned iteration = 0; iteration < MaxIterations; ++iteration) {
        const uint32_t t = now();
        if (t - start >= minimumMs + TimeoutMs) break;
        for (unsigned i = 0; i < 64; ++i) {
            if (transport_.receive() < 0) break;
            lastActivity = t;
        }
        if (t - start >= minimumMs && t - lastActivity >= QuietMs) return true;
        wait();
    }
    return false;
}

bool WriteSession::read(Snapshot& snapshot) {
    failedRegister_ = 0;
    if (!drain(QuietMs)) {
        lastReadError_ = Error::Transport;
        return false;
    }
    Poller poller(transport_, address_);
    const uint32_t start = now();
    for (unsigned iteration = 0; iteration < MaxIterations && now() - start < 3000; ++iteration) {
        poller.tick(now());
        if (poller.diagnostics().completedCycles) {
            lastReadError_ = poller.lastError();
            failedRegister_ = poller.failedRegister;
            if (poller.hasSnapshot()) {
                snapshot = poller.snapshot();
                return true;
            }
            // A new Poller would otherwise bypass the failed-cycle quarantine.
            drain(TimeoutMs);
            return false;
        }
        wait();
    }
    lastReadError_ = Error::Timeout;
    drain(TimeoutMs);
    return false;
}

WriteOutcome WriteSession::write(Register target, uint16_t value) {
    const uint16_t reg = target == Register::Voltage ? 8 : target == Register::Current ? 9 : 18;
    uint8_t request[8] = {address_, 6, 0, static_cast<uint8_t>(reg),
                          static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value), 0, 0};
    const uint16_t crc = crc16(request, 6);
    request[6] = static_cast<uint8_t>(crc);
    request[7] = static_cast<uint8_t>(crc >> 8);
    if (!allowedWriteRequest(request, sizeof(request))) return WriteOutcome::Rejected;
    if (!drain(QuietMs)) return WriteOutcome::Unknown;
    if (!transport_.send(request, sizeof(request))) {
        drain(TimeoutMs);
        return WriteOutcome::Unknown;
    }

    uint8_t response[9] = {};
    size_t size = 0;
    const uint32_t start = now();
    uint32_t lastActivity = start;
    for (unsigned iteration = 0; iteration < MaxIterations; ++iteration) {
        const uint32_t t = now();
        if (t - start >= TimeoutMs) break;
        for (unsigned i = 0; i < 64; ++i) {
            const int byte = transport_.receive();
            if (byte < 0) break;
            if (byte > 255) size = sizeof(response);
            else if (size < sizeof(response)) response[size++] = static_cast<uint8_t>(byte);
            lastActivity = t;
        }
        if (size && t - lastActivity >= QuietMs) {
            if (size == 8 && memcmp(response, request, 8) == 0)
                return WriteOutcome::Acknowledged;
            if (size == 5 && response[0] == address_ && response[1] == 0x86 &&
                response[2] >= 1 && response[2] <= 3 &&
                crc16(response, 3) == (uint16_t(response[4]) << 8 | response[3]))
                return WriteOutcome::Rejected;
            break;
        }
        wait();
    }
    // Quarantine an extra response window before readback. RTU has no request ID.
    drain(TimeoutMs);
    return WriteOutcome::Unknown;
}

WriteOutcome WriteSession::step(Register target, uint16_t value, Snapshot& expected) {
    const WriteOutcome result = write(target, value);
    Snapshot changed = expected;
    switch (target) {
    case Register::Voltage: changed.setVoltageMv = uint32_t(value) * 10; break;
    case Register::Current: changed.setCurrentMa = value; break;
    case Register::Output: changed.outputEnabled = value != 0; break;
    }
    Snapshot observed{};
    if (!read(observed)) return WriteOutcome::Unknown;
    if (result == WriteOutcome::Acknowledged && sameControlState(observed, changed)) {
        expected = observed;
        return result;
    }
    if (result == WriteOutcome::Rejected && sameControlState(observed, expected)) return result;
    return WriteOutcome::Unknown;
}

WriteOutcome WriteSession::execute(WriteAction action, uint32_t voltageMv,
                                   uint32_t currentMa, const Snapshot& before) {
    // No action may report success when its build has no corresponding write capability.
    const uint16_t requiredRegister = action == WriteAction::Set ? 8 : 18;
    if (!registerEnabled(requiredRegister, action == WriteAction::Enable ? 1 : 0)) return WriteOutcome::Rejected;
    Snapshot expected{};
    if (!read(expected) || !sameControlState(before, expected)) return WriteOutcome::Rejected;
    if (action == WriteAction::Disable) {
        if (voltageMv || currentMa) return WriteOutcome::Rejected;
        return expected.outputEnabled ? step(Register::Output, 0, expected) : WriteOutcome::Acknowledged;
    }
    if (expected.outputEnabled || expected.protectionState || voltageMv > 60000 ||
        voltageMv % 10 || currentMa > 6000 || !expected.ovpMv || !expected.ocpMa ||
        voltageMv > expected.ovpMv || currentMa > expected.ocpMa ||
        (expected.oppMw && uint64_t(voltageMv) * currentMa > uint64_t(expected.oppMw) * 1000))
        return WriteOutcome::Rejected;
    if (action == WriteAction::Enable) {
        if (!voltageMv || !currentMa || voltageMv != expected.setVoltageMv ||
            currentMa != expected.setCurrentMa) return WriteOutcome::Rejected;
        return step(Register::Output, 1, expected);
    }
    if (action != WriteAction::Set) return WriteOutcome::Rejected;
    // Reduce a dimension first if raising the other, so intermediate U*I
    // cannot exceed the greater of the starting and requested products.
    const bool currentFirst = currentMa < expected.setCurrentMa && voltageMv > expected.setVoltageMv;
    const Register targets[] = {currentFirst ? Register::Current : Register::Voltage,
                                currentFirst ? Register::Voltage : Register::Current};
    bool wrote = false;
    for (Register target : targets) {
        const bool voltage = target == Register::Voltage;
        const uint32_t previous = voltage ? expected.setVoltageMv : expected.setCurrentMa;
        const uint32_t desired = voltage ? voltageMv : currentMa;
        if (previous == desired) continue;
        const WriteOutcome result = step(target, static_cast<uint16_t>(voltage ? desired / 10 : desired), expected);
        if (result != WriteOutcome::Acknowledged)
            return wrote ? WriteOutcome::Unknown : result;
        wrote = true;
    }
    return WriteOutcome::Acknowledged;
}

} // namespace riden
