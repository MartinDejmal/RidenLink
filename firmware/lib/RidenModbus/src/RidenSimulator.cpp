#include "RidenSimulator.h"
#include "RidenMemories.h"
#include <string.h>

namespace riden {

SimulatorTransport::SimulatorTransport(uint8_t address, uint16_t protocolVersion,
                                       int16_t externalTemperatureC)
    : address_(address), protocolVersion_(protocolVersion),
      externalTemperatureC_(externalTemperatureC), response_{}, size_(0), offset_(0) {}

bool SimulatorTransport::send(const uint8_t* bytes, size_t size) {
    if (!bytes || size != 8 || offset_ != size_) return false;
#ifdef RIDEN_WRITE_TEST
    if (bytes[1] == 6) return sendWrite(bytes);
    readyMs_ = nowMs_;
#endif
    const uint16_t first = (uint16_t(bytes[2]) << 8) | bytes[3];
    const uint16_t count = (uint16_t(bytes[4]) << 8) | bytes[5];
    uint8_t expected[8];
    if (!makeReadRequest(address_, first, count, expected) ||
        memcmp(expected, bytes, sizeof(expected)) != 0) return false;

    const uint16_t identity[] = {60062, 0x1234, 0xabcd, 142};
    const uint16_t protocol[] = {0x1234, protocolVersion_};
#ifdef RIDEN_WRITE_TEST
    if (first == 512 && lose512_) { lose512_ = false; return true; }
    const uint16_t data[] = {0x7001, voltageRaw_, currentRaw_, 4800,
                             uint16_t(outputEnabled_ ? voltageRaw_ : 0), 0, 0, 0};
    const uint16_t state[] = {uint16_t(outputEnabled_ ? 0x0100 : 0)};
    const uint16_t limits[] = {ovpRaw_, ocpRaw_, uint16_t(oppRaw_ >> 16),
                               uint16_t(oppRaw_), 0, 0, 0, 0};
#else
    const uint16_t data[] = {0x7001, 1250, 1500, 4800, 1234, 1234, 0, 1523};
    const uint16_t state[] = {0x0100};
    const uint16_t limits[] = {1400, 2000, 0, 2200, 0, 0, 0, 0};
#endif
    const uint16_t temperature[] = {32, static_cast<uint16_t>(externalTemperatureC_)};

    const uint16_t legacyTemp[] = {0, 28};
    const uint16_t legacyData[] = {330, 750, 0, 0, 0, 0, 2875};
    const uint16_t legacyState[] = {0, 0, 0};
    uint16_t memories[MemoryRegisterCount] = {};
    for (size_t slot = 0; slot < MemorySlotCount; ++slot) {
        const uint16_t n = static_cast<uint16_t>(slot);
        memories[slot * 6] = static_cast<uint16_t>(330 + n * 100);
        memories[slot * 6 + 1] = static_cast<uint16_t>(500 + n * 100);
        memories[slot * 6 + 2] = static_cast<uint16_t>(450 + n * 100);
        memories[slot * 6 + 3] = static_cast<uint16_t>(750 + n * 100);
        memories[slot * 6 + 4] = static_cast<uint16_t>(n / 9);
        memories[slot * 6 + 5] = static_cast<uint16_t>(n * 1000);
    }
    // M0 denotes the active setpoints and protections.
    memories[0] = data[1];
    memories[1] = data[2];
    for (size_t i = 0; i < 4; ++i) memories[2 + i] = limits[i];
    const uint16_t* words;
    switch (first) {
    case 0: words = identity; break;
    case 4: words = legacyTemp; break;
    case 8: words = legacyData; break;
    case 16: words = legacyState; break;
    case 512: words = protocol; break;
    case 515: words = data; break;
    case 516: words = data + 1; break;
    case 519: words = data + 4; break;
    case 525: words = state; break;
    case 527: words = temperature; break;
    case 538: words = limits; break;
    case MemoryFirstRegister:
        if (protocolVersion_ != 8) return false;
        words = memories;
        break;
    default: return false;
    }

    response_[0] = address_;
    response_[1] = 3;
    response_[2] = static_cast<uint8_t>(count * 2);
    for (uint16_t i = 0; i < count; ++i) {
        response_[3 + 2 * i] = static_cast<uint8_t>(words[i] >> 8);
        response_[4 + 2 * i] = static_cast<uint8_t>(words[i]);
    }
    const size_t contentSize = 3 + count * 2;
    const uint16_t crc = crc16(response_, contentSize);
    response_[contentSize] = static_cast<uint8_t>(crc);
    response_[contentSize + 1] = static_cast<uint8_t>(crc >> 8);
    size_ = contentSize + 2;
    offset_ = 0;
    return true;
}

int SimulatorTransport::receive() {
#ifdef RIDEN_WRITE_TEST
    if (uint32_t(nowMs_ - readyMs_) >= 0x80000000u) return -1;
#endif
    return offset_ < size_ ? response_[offset_++] : -1;
}

#ifdef RIDEN_WRITE_TEST
void SimulatorTransport::panel(uint16_t voltageRaw, uint16_t currentRaw, bool enabled) {
    voltageRaw_ = voltageRaw;
    currentRaw_ = currentRaw;
    outputEnabled_ = enabled;
}

bool SimulatorTransport::sendWrite(const uint8_t* bytes) {
    const uint16_t reg = (uint16_t(bytes[2]) << 8) | bytes[3];
    const uint16_t value = (uint16_t(bytes[4]) << 8) | bytes[5];
    const uint16_t crc = crc16(bytes, 6);
    if (address_ != bytes[0] || protocolVersion_ != 8 ||
        crc != (uint16_t(bytes[7]) << 8 | bytes[6])) return false;
    if (!((reg == 8 && value <= 6000) || (reg == 9 && value <= 6000) ||
          (reg == 18 && value <= 1))) return false;
    ++writes_;
    const WriteFault fault = faultAfter_ && --faultAfter_ == 0 ? fault_ : WriteFault::None;
    readyMs_ = nowMs_;
    offset_ = 0;
    size_ = 8;
    memcpy(response_, bytes, size_);
    if (fault == WriteFault::Reject || (outputEnabled_ && reg != 18)) {
        response_[1] = 0x86; response_[2] = 3; size_ = 5;
    } else {
        if (fault != WriteFault::Ignore) {
            if (reg == 8) voltageRaw_ = value;
            if (reg == 9) currentRaw_ = value;
            if (reg == 18) outputEnabled_ = value != 0;
        }
        if (fault == WriteFault::Lost) { size_ = 0; return true; }
        if (fault == WriteFault::Late) readyMs_ += 260;
        if (fault == WriteFault::WrongEcho) response_[5] ^= 1;
        if (fault == WriteFault::WrongAddress) response_[0] ^= 1;
        if (fault == WriteFault::WrongFunction) response_[1] = 3;
    }
    const uint16_t responseCrc = crc16(response_, size_ - 2);
    response_[size_ - 2] = static_cast<uint8_t>(responseCrc);
    response_[size_ - 1] = static_cast<uint8_t>(responseCrc >> 8);
    if (fault == WriteFault::Corrupt) response_[size_ - 1] ^= 1;
    if (fault == WriteFault::Extra) response_[size_++] = 0;
    if (fault == WriteFault::Truncated) --size_;
    return true;
}
#endif

} // namespace riden
