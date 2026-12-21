#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace riden {
constexpr size_t OtaTrailerSize = 96;

// The trailer is inside the signed body immediately before the RSA signature.
inline bool compatibleOtaTrailer(const uint8_t* trailer, const char* target) {
    constexpr char magic[] = "RIDENLINK-OTA1";
    constexpr char privateMagic[] = "RIDENLINK-PRV1";
    static_assert(sizeof(magic) == sizeof(privateMagic), "marker lengths must match");
    if (memcmp(trailer, magic, sizeof(magic)) != 0 &&
        memcmp(trailer, privateMagic, sizeof(privateMagic)) != 0) return false;
    size_t cursor = sizeof(magic);
    const size_t targetLength = strlen(target) + 1;
    if (targetLength > OtaTrailerSize - cursor ||
        memcmp(trailer + cursor, target, targetLength) != 0) return false;
    cursor += targetLength;
    const size_t versionStart = cursor;
    while (cursor < OtaTrailerSize && trailer[cursor] != 0) {
        const auto c = trailer[cursor++];
        const bool alphanumeric = (c >= '0' && c <= '9') ||
            (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!alphanumeric && (cursor == versionStart + 1 ||
            (c != '.' && c != '_' && c != '-'))) return false;
    }
    if (cursor == versionStart || cursor - versionStart > 40 ||
        cursor == OtaTrailerSize) return false;
    while (cursor < OtaTrailerSize) {
        if (trailer[cursor++] != 0) return false;
    }
    return true;
}
}
