#include "RidenMemories.h"

namespace riden {
namespace {
constexpr uint32_t TimeoutMs = 250;
constexpr uint32_t QuietMs = 5;
constexpr unsigned MaxIterations = 100000;
constexpr size_t FrameSize = 5 + 2 * MemoryRegisterCount;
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
    const uint16_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (pending.year < 2000 || pending.year > 2099 || pending.month < 1 || pending.month > 12 ||
        pending.day < 1 || pending.hour > 23 || pending.minute > 59 || pending.second > 59) {
        recover();
        return Error::InvalidData;
    }
    const bool leap = pending.year % 4 == 0;
    if (pending.day > days[pending.month - 1] + (pending.month == 2 && leap ? 1 : 0)) {
        recover();
        return Error::InvalidData;
    }
    clock = pending;
    return Error::None;
}

} // namespace riden
