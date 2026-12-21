#include "OtaTrailer.h"
#include <cassert>
#include <cstring>

int main() {
    constexpr char target[] = "0,0,115200,1,0,1,1";
    uint8_t trailer[riden::OtaTrailerSize]{};
    const char valid[] = "RIDENLINK-OTA1\0" "0,0,115200,1,0,1,1\0" "0.8.0-rc1";
    memcpy(trailer, valid, sizeof(valid));
    assert(riden::compatibleOtaTrailer(trailer, target));
    memcpy(trailer, "RIDENLINK-PRV1", 15);
    assert(riden::compatibleOtaTrailer(trailer, target));
    memcpy(trailer, valid, sizeof(valid));
    assert(!riden::compatibleOtaTrailer(trailer, "0,0,115200,1,0,1,0"));
    constexpr char longVersion[] = "RIDENLINK-OTA1\0" "0,0,115200,1,0,1,1\0"
        "0123456789012345678901234567890123456789";
    memset(trailer, 0, sizeof(trailer));
    memcpy(trailer, longVersion, sizeof(longVersion));
    assert(riden::compatibleOtaTrailer(trailer, target));
    trailer[sizeof(longVersion) - 1] = '0';
    assert(!riden::compatibleOtaTrailer(trailer, target));
    memset(trailer, 0, sizeof(trailer));
    memcpy(trailer, valid, sizeof(valid));
    trailer[0] = 'X';
    assert(!riden::compatibleOtaTrailer(trailer, target));
    memcpy(trailer, valid, sizeof(valid));
    trailer[sizeof(valid) - 1] = '!';
    assert(!riden::compatibleOtaTrailer(trailer, target));
    memcpy(trailer, valid, sizeof(valid));
    trailer[sizeof(valid) + 1] = 1;
    assert(!riden::compatibleOtaTrailer(trailer, target));
    memset(trailer, 'x', sizeof(trailer));
    memcpy(trailer, valid, sizeof(valid) - 1);
    assert(!riden::compatibleOtaTrailer(trailer, target));
}
