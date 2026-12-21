#include "RidenMemories.h"
#include <string.h>

namespace riden {
namespace {
constexpr uint32_t TimeoutMs = 250;
constexpr uint32_t QuietMs = 5;
constexpr unsigned MaxIterations = 100000;
constexpr size_t FrameSize = 5 + 2 * MemoryRegisterCount;
bool settingsWritesEnabled() {
#ifdef RIDEN_WRITE_SETTINGS
    return true;
#else
    return false;
#endif
}
bool off(const Snapshot& snapshot) {
    return !snapshot.outputEnabled && !snapshot.protectionState &&
           !snapshot.outputVoltageMv && !snapshot.outputCurrentMa && !snapshot.outputPowerMw;
}
bool validClock(const PanelClock& clock) {
    const uint16_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return clock.year >= 2000 && clock.year <= 2099 && clock.month >= 1 && clock.month <= 12 &&
           clock.day >= 1 && clock.day <= days[clock.month - 1] + (clock.month == 2 && clock.year % 4 == 0 ? 1 : 0) &&
           clock.hour <= 23 && clock.minute <= 59 && clock.second <= 59;
}
uint32_t seconds(const PanelClock& clock) {
    const uint16_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint32_t elapsed = 0;
    for (uint16_t year = 2000; year < clock.year; ++year) elapsed += 365 + (year % 4 == 0);
    for (uint16_t month = 1; month < clock.month; ++month)
        elapsed += days[month - 1] + (month == 2 && clock.year % 4 == 0);
    return ((elapsed + clock.day - 1) * 24 + clock.hour) * 3600 + clock.minute * 60 + clock.second;
}
bool validSlot(const MemorySlot& s) {
    return s.voltageMv <= 60000 && s.voltageMv % 10 == 0 && s.currentMa <= 6100 &&
           s.ovpMv > 0 && s.ovpMv <= 62000 && s.ovpMv % 10 == 0 &&
           s.ocpMa > 0 && s.ocpMa <= 6200 &&
           s.oppMw <= 360000 && s.oppMw % 10 == 0 &&
           s.voltageMv <= s.ovpMv && s.currentMa <= s.ocpMa &&
           (!s.oppMw || uint64_t(s.voltageMv) * s.currentMa <= uint64_t(s.oppMw) * 1000);
}
bool equalSlot(const MemorySlot& a, const MemorySlot& b) {
    return a.voltageMv == b.voltageMv && a.currentMa == b.currentMa &&
           a.ovpMv == b.ovpMv && a.ocpMa == b.ocpMa && a.oppMw == b.oppMw;
}
bool equalSettings(const PanelSettings& a, const PanelSettings& b) {
    return a.brightness == b.brightness && a.muted == b.muted && a.language == b.language && a.logo == b.logo;
}
}

bool supportsMemories(const Snapshot& snapshot) {
    return snapshot.model == 60062 && snapshot.serial != 0 &&
           snapshot.firmwareVersion == 142 && snapshot.protocolVersion == 8 &&
           snapshot.firmwareExtension == 0x7001;
}

MemoryReader::MemoryReader(Transport& transport, uint32_t (*millisFn)(),
                           void (*yieldFn)(), uint8_t address)
    : transport_(transport), millisFn_(millisFn), yieldFn_(yieldFn), address_(address) {}

bool MemoryReader::drain(uint32_t minimumMs) {
    const uint32_t start = millisFn_();
    uint32_t lastActivity = start;
    for (unsigned iteration = 0; iteration < MaxIterations; ++iteration) {
        const uint32_t now = millisFn_();
        if (now - start >= minimumMs + TimeoutMs) break;
        // Bound each pass even if the stream never becomes quiet.
        for (size_t i = 0; i < 128; ++i) {
            if (transport_.receive() < 0) break;
            lastActivity = now;
        }
        if (now - start >= minimumMs && now - lastActivity >= QuietMs) return true;
        yieldFn_();
    }
    return false;
}

bool MemoryReader::recover() {
    if (!millisFn_ || !yieldFn_) return false;
    ready_ = drain(TimeoutMs);
    return ready_;
}

Error MemoryReader::receive(uint16_t count, uint16_t* words) {
    uint8_t response[FrameSize] = {};
    const size_t responseSize = 5 + 2 * count;
    size_t size = 0;
    const uint32_t start = millisFn_();
    uint32_t lastActivity = start;
    for (unsigned iteration = 0; iteration < MaxIterations; ++iteration) {
        const uint32_t now = millisFn_();
        if (now - start >= TimeoutMs) break;

        // Drain more than a full response in one pass so surplus bytes are detected.
        for (size_t i = 0; i <= responseSize; ++i) {
            const int byte = transport_.receive();
            if (byte < 0) break;
            if (byte > 255 || size == responseSize) return Error::Length;
            response[size++] = static_cast<uint8_t>(byte);
            lastActivity = now;
        }
        if (size && now - lastActivity >= QuietMs) {
            const size_t expected = size >= 2 && response[1] == 0x83 ? 5 : responseSize;
            if (size != expected) return Error::Length;
            return parseReadResponse(response, size, address_, count, words, exceptionCode_);
        }
        yieldFn_();
    }
    return size ? Error::Length : Error::Timeout;
}

Error MemoryReader::readWords(uint16_t first, uint16_t count, uint16_t* words) {
    exceptionCode_ = 0;
    if (!millisFn_ || !yieldFn_) return Error::Transport;

    uint8_t request[8];
    if (!makeReadRequest(address_, first, count, request))
        return Error::Address;
    if (!ready_ && !recover()) return Error::Transport;
    ready_ = false;
    if (!drain(QuietMs)) return Error::Transport;

    const Error result = transport_.send(request, sizeof(request)) ?
        receive(count, words) : Error::Transport;
    // Success already waited for RTU quiet. On failure retain the bus through
    // a full extra response window before allowing another owner to transmit.
    ready_ = result == Error::None || drain(TimeoutMs);
    return result;
}

Error MemoryReader::read(const Snapshot& identity, MemoryBank& bank) {
    exceptionCode_ = 0;
    if (!supportsMemories(identity)) return Error::UnsupportedDevice;
    uint16_t words[MemoryRegisterCount] = {};
    const Error result = readWords(MemoryFirstRegister, MemoryRegisterCount, words);
    if (result != Error::None) return result;

    MemoryBank pending{};
    for (size_t slot = 0; slot < MemorySlotCount; ++slot) {
        const uint16_t* w = words + slot * 6;
        const uint32_t rawPower = (uint32_t(w[4]) << 16) | w[5];
        if (rawPower > UINT32_MAX / 10u) {
            recover();
            return Error::InvalidData;
        }
        pending.slots[slot] = {uint32_t(w[0]) * 10u, w[1],
                               uint32_t(w[2]) * 10u, w[3], rawPower * 10u};
    }
    bank = pending;
    return Error::None;
}

Error MemoryReader::readPanelClock(const Snapshot& identity, PanelClock& clock) {
    exceptionCode_ = 0;
    if (!supportsMemories(identity)) return Error::UnsupportedDevice;
    if (identity.outputEnabled || identity.protectionState || identity.outputVoltageMv ||
        identity.outputCurrentMa || identity.outputPowerMw) return Error::InvalidData;
    uint16_t words[PanelClockRegisterCount] = {};
    const Error result = readWords(PanelClockFirstRegister, PanelClockRegisterCount, words);
    if (result != Error::None) return result;

    const PanelClock pending{words[0], words[1], words[2], words[3], words[4], words[5]};
    if (!validClock(pending)) {
        recover();
        return Error::InvalidData;
    }
    clock = pending;
    return Error::None;
}

bool MemoryReader::freshOff(const Snapshot& identity, Snapshot& observed) {
    if (!supportsMemories(identity) || !off(identity) || !millisFn_ || !yieldFn_) return false;
    if (!ready_ && !recover()) return false;
    WriteSession session(transport_, millisFn_, yieldFn_, address_);
    if (!session.read(observed)) {
        recover();
        return false;
    }
    return supportsMemories(observed) && observed.serial == identity.serial && off(observed);
}

WriteOutcome MemoryReader::writeWord(const Snapshot& identity, uint16_t reg, uint16_t value) {
    uint8_t request[8] = {address_, 6, uint8_t(reg >> 8), uint8_t(reg), uint8_t(value >> 8), uint8_t(value), 0, 0};
    const uint16_t crc = crc16(request, 6);
    request[6] = uint8_t(crc);
    request[7] = uint8_t(crc >> 8);
    Snapshot observed{};
    if (!allowedWriteRequest(request, sizeof(request)) || !freshOff(identity, observed))
        return WriteOutcome::Rejected;
    ready_ = false;
    if (!drain(QuietMs)) return WriteOutcome::Unknown;
    if (transport_.send(request, sizeof(request))) {
        uint8_t response[9]{};
        size_t size = 0;
        const uint32_t start = millisFn_();
        uint32_t last = start;
        for (unsigned iteration = 0; iteration < MaxIterations; ++iteration) {
            const uint32_t now = millisFn_();
            if (now - start >= TimeoutMs) break;
            for (size_t i = 0; i < sizeof(response); ++i) {
                const int byte = transport_.receive();
                if (byte < 0) break;
                if (byte > 255 || size == sizeof(response)) {
                    size = sizeof(response);
                    break;
                }
                response[size++] = uint8_t(byte);
                last = now;
            }
            if (size && now - last >= QuietMs) {
                if (size == 8 && memcmp(response, request, 8) == 0) {
                    ready_ = true;
                    return WriteOutcome::Acknowledged;
                }
                break;
            }
            yieldFn_();
        }
    }
    recover();
    return WriteOutcome::Unknown;
}

Error MemoryReader::readPanelSettings(const Snapshot& identity, PanelSettings& settings) {
    if (!supportsMemories(identity)) return Error::UnsupportedDevice;
    if (!off(identity)) return Error::InvalidData;
    uint16_t language{}, display[2]{}, mute{};
    Error result = readWords(590, 1, &language);
    if (result == Error::None) result = readWords(660, 2, display);
    if (result == Error::None) result = readWords(720, 1, &mute);
    if (result != Error::None) return result;
    if (language > 4 || display[0] > 1 || display[1] > 5 || mute > 1) return Error::InvalidData;
    settings = {display[1], mute != 0, language, display[0] != 0};
    return Error::None;
}

WriteOutcome MemoryReader::writePanelSettings(const Snapshot& identity, const PanelSettings& previous, const PanelSettings& desired) {
    if (!settingsWritesEnabled() || desired.language > 4 || desired.brightness > 5) return WriteOutcome::Rejected;
    Snapshot observed{};
    PanelSettings before{};
    if (!freshOff(identity, observed) || readPanelSettings(observed, before) != Error::None || !equalSettings(previous, before))
        return WriteOutcome::Rejected;
    const uint16_t regs[] = {590, 660, 661, 720};
    const uint16_t prior[] = {before.language, before.logo, before.brightness, before.muted};
    const uint16_t values[] = {desired.language, desired.logo, desired.brightness, desired.muted};
    const uint16_t saves[] = {0x5A22, 0x5A11, 0x5A11, 0x5A44};
    unsigned changed = 0;
    for (size_t i = 0; i < 4; ++i) if (values[i] != prior[i]) ++changed;
    if (changed > 1) return WriteOutcome::Rejected;
    bool wrote = false;
    for (size_t i = 0; i < 4; ++i) {
        if (values[i] == prior[i]) continue;
        const WriteOutcome result = writeWord(identity, regs[i], values[i]);
        if (result != WriteOutcome::Acknowledged) return wrote ? WriteOutcome::Unknown : result;
        wrote = true;
    }
    PanelSettings after{};
    if (!freshOff(identity, observed) || readPanelSettings(observed, after) != Error::None ||
        !equalSettings(desired, after)) return WriteOutcome::Unknown;
    for (size_t i = 0; i < 4; ++i) {
        if (values[i] == prior[i] || (i == 2 && values[1] != prior[1])) continue;
        if (writeWord(identity, 889, saves[i]) != WriteOutcome::Acknowledged) return WriteOutcome::Unknown;
    }
    if (!freshOff(identity, observed) || readPanelSettings(observed, after) != Error::None ||
        !equalSettings(desired, after)) return WriteOutcome::Unknown;
    return WriteOutcome::Acknowledged;
}

WriteOutcome MemoryReader::writePanelClock(const Snapshot& identity, const PanelClock& desired) {
    if (!settingsWritesEnabled() || !validClock(desired)) return WriteOutcome::Rejected;
    Snapshot observed{};
    PanelClock before{};
    if (!freshOff(identity, observed) || readPanelClock(observed, before) != Error::None)
        return WriteOutcome::Rejected;
    // Keep the intermediate calendar date valid, including month and leap-day changes.
    const uint16_t regs[] = {50,48,49,50,51,52,53};
    const uint16_t values[] = {1,desired.year,desired.month,desired.day,desired.hour,desired.minute,desired.second};
    bool wrote = false;
    for (size_t i = 0; i < 7; ++i) {
        if (i == 0 && before.year == desired.year && before.month == desired.month) continue;
        const WriteOutcome result = writeWord(identity, regs[i], values[i]);
        if (result != WriteOutcome::Acknowledged) return wrote ? WriteOutcome::Unknown : result;
        wrote = true;
    }
    PanelClock after{};
    if (!freshOff(identity, observed) || readPanelClock(observed, after) != Error::None)
        return WriteOutcome::Unknown;
    const uint32_t target = seconds(desired);
    const uint32_t actual = seconds(after);
    return actual >= target && actual - target <= 2 ? WriteOutcome::Acknowledged : WriteOutcome::Unknown;
}

WriteOutcome MemoryReader::writeMemory(const Snapshot& identity, uint8_t slot, const MemorySlot& previous, const MemorySlot& desired) {
    if (!slot || slot >= MemorySlotCount) return WriteOutcome::Rejected;
    return writeSlot(identity, slot, previous, desired);
}

WriteOutcome MemoryReader::writeProtections(const Snapshot& identity, uint32_t ovpMv, uint32_t ocpMa, uint32_t oppMw) {
    return writeSlot(identity, 0, {identity.setVoltageMv, identity.setCurrentMa, identity.ovpMv, identity.ocpMa, identity.oppMw},
                     {identity.setVoltageMv, identity.setCurrentMa, ovpMv, ocpMa, oppMw});
}

WriteOutcome MemoryReader::writeSlot(const Snapshot& identity, uint8_t slot, const MemorySlot& previous, const MemorySlot& desired) {
    if (!settingsWritesEnabled() || !validSlot(desired) || !validSlot(previous)) return WriteOutcome::Rejected;
    Snapshot observed{};
    MemoryBank before{};
    if (!freshOff(identity, observed) || read(observed, before) != Error::None ||
        observed.setVoltageMv != identity.setVoltageMv || observed.setCurrentMa != identity.setCurrentMa)
        return WriteOutcome::Rejected;
    if (!equalSlot(previous, before.slots[slot]) || (!slot &&
        (observed.ovpMv != previous.ovpMv || observed.ocpMa != previous.ocpMa || observed.oppMw != previous.oppMw)))
        return WriteOutcome::Rejected;
    if (!slot && (previous.voltageMv != desired.voltageMv || previous.currentMa != desired.currentMa))
        return WriteOutcome::Rejected;
    const uint16_t values[] = {uint16_t(desired.voltageMv / 10), uint16_t(desired.currentMa),
        uint16_t(desired.ovpMv / 10), uint16_t(desired.ocpMa), 0, uint16_t(desired.oppMw / 10)};
    const uint16_t old[] = {uint16_t(previous.voltageMv / 10), uint16_t(previous.currentMa),
        uint16_t(previous.ovpMv / 10), uint16_t(previous.ocpMa), 0, uint16_t(previous.oppMw / 10)};
    // Increase thresholds before setpoints, decrease them after setpoints.
    // The final full-bank read also catches firmware clamping or unrelated changes.
    const bool currentFirst = desired.currentMa < previous.currentMa && desired.voltageMv > previous.voltageMv;
    const bool powerIncrease = previous.oppMw && (!desired.oppMw || desired.oppMw > previous.oppMw);
    const uint16_t order[] = {2,3,5,uint16_t(currentFirst ? 1 : 0),uint16_t(currentFirst ? 0 : 1),2,3,5};
    MemoryBank expected = before;
    bool wrote = false;
    for (size_t step = 0; step < 8; ++step) {
        const uint16_t i = order[step];
        if ((!slot && i < 2) || values[i] == old[i]) continue;
        if ((i == 2 || i == 3) && ((step < 2) != (values[i] > old[i]))) continue;
        if (i == 5 && ((step == 2) != powerIncrease)) continue;
        const WriteOutcome result = writeWord(identity, uint16_t(MemoryFirstRegister + slot * 6 + i), values[i]);
        if (result != WriteOutcome::Acknowledged) return wrote ? WriteOutcome::Unknown : result;
        wrote = true;
        MemorySlot& changed = expected.slots[slot];
        switch (i) {
        case 0: changed.voltageMv = desired.voltageMv; break;
        case 1: changed.currentMa = desired.currentMa; break;
        case 2: changed.ovpMv = desired.ovpMv; break;
        case 3: changed.ocpMa = desired.ocpMa; break;
        case 5: changed.oppMw = desired.oppMw; break;
        }
        // Some panel revisions expose the OPP change after acknowledging it.
        // Wait for propagation, never re-send FC06 on an ambiguous result.
        if (i == 5 && !drain(200)) return WriteOutcome::Unknown;
        MemoryBank checked{};
        if (!freshOff(identity, observed) || read(observed, checked) != Error::None ||
            observed.setVoltageMv != identity.setVoltageMv || observed.setCurrentMa != identity.setCurrentMa)
            return WriteOutcome::Unknown;
        for (size_t n = 0; n < MemorySlotCount; ++n)
            if (!equalSlot(checked.slots[n], expected.slots[n])) return WriteOutcome::Unknown;
    }
    MemoryBank after{};
    if (!freshOff(identity, observed) || read(observed, after) != Error::None ||
        observed.setVoltageMv != identity.setVoltageMv || observed.setCurrentMa != identity.setCurrentMa)
        return WriteOutcome::Unknown;
    for (size_t i = 0; i < MemorySlotCount; ++i)
        if (!equalSlot(after.slots[i], i == slot ? desired : before.slots[i])) return WriteOutcome::Unknown;
    if (!slot && (observed.ovpMv != desired.ovpMv || observed.ocpMa != desired.ocpMa ||
                  observed.oppMw != desired.oppMw)) return WriteOutcome::Unknown;
    return WriteOutcome::Acknowledged;
}

} // namespace riden
