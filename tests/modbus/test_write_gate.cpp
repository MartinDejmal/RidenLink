#include "RidenWriteSession.h"
#include <assert.h>

using namespace riden;

bool writeAllowed(uint16_t reg, uint16_t value) {
    uint8_t bytes[8] = {1, 6, uint8_t(reg >> 8), uint8_t(reg), uint8_t(value >> 8), uint8_t(value), 0, 0};
    uint16_t crc = crc16(bytes, 6);
    bytes[6] = uint8_t(crc);
    bytes[7] = uint8_t(crc >> 8);
    bool allowed = allowedWriteRequest(bytes, 8);
    bytes[7] ^= 0x80;
    assert(!allowedWriteRequest(bytes, 8));
    assert(!allowedWriteRequest(bytes, 7));
    return allowed;
}

int main() {
#ifdef RIDEN_WRITE_SETPOINTS
    assert(writeAllowed(8, 6000));
    assert(writeAllowed(9, 6000));
#else
    assert(!writeAllowed(8, 0));
    assert(!writeAllowed(9, 0));
#endif
#ifdef RIDEN_WRITE_OUTPUT
    assert(writeAllowed(18, 0));
#ifdef RIDEN_WRITE_SETPOINTS
    assert(writeAllowed(18, 1));
#else
    assert(!writeAllowed(18, 1));
#endif
#else
    assert(!writeAllowed(18, 0));
    assert(!writeAllowed(18, 1));
#endif
    assert(!writeAllowed(8, 6001));
    assert(!writeAllowed(9, 6001));
    assert(!writeAllowed(18, 2));
    assert(!writeAllowed(16, 0));
    assert(!writeAllowed(516, 1));
#ifdef RIDEN_WRITE_SETTINGS
    assert(writeAllowed(48, 2026));
    assert(writeAllowed(590, 4));
    assert(writeAllowed(660, 1));
    assert(writeAllowed(661, 5));
    assert(writeAllowed(720, 1));
    assert(writeAllowed(889, 0x5A11));
    assert(writeAllowed(889, 0x5A22));
    assert(writeAllowed(889, 0x5A44));
    assert(writeAllowed(922, 6200));
    assert(writeAllowed(923, 6200));
    assert(writeAllowed(927, 6100));
    assert(writeAllowed(979, 36000));
#else
    assert(!writeAllowed(48, 2026));
    assert(!writeAllowed(590, 4));
    assert(!writeAllowed(661, 5));
    assert(!writeAllowed(889, 0x5A11));
    assert(!writeAllowed(922, 6100));
#endif
    assert(!writeAllowed(48, 2100));
    assert(!writeAllowed(49, 13));
    assert(!writeAllowed(50, 0));
    assert(!writeAllowed(590, 5));
    assert(!writeAllowed(661, 6));
    assert(!writeAllowed(720, 2));
    assert(!writeAllowed(920, 0));
    assert(!writeAllowed(921, 0));
    assert(!writeAllowed(19, 1));
    assert(!writeAllowed(687, 0));
    assert(!writeAllowed(922, 0));
    assert(!writeAllowed(923, 0));
    assert(!writeAllowed(922, 6201));
    assert(!writeAllowed(927, 6101));
    assert(!writeAllowed(924, 1));
    assert(!writeAllowed(979, 36001));
    assert(!writeAllowed(665, 1));
    assert(!writeAllowed(889, 0x1234));
}
