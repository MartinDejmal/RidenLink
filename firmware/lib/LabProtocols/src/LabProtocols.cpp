#include "LabProtocols.h"

#include <stdio.h>
#include <string.h>

namespace lab {
namespace {
constexpr int16_t SyntaxError = -102;
constexpr int16_t UndefinedHeader = -113;
constexpr int16_t ReadOnly = -203;
constexpr int16_t StaleData = -230;
constexpr int16_t QueueOverflow = -350;

const char* description(int16_t code) {
    switch (code) {
    case SyntaxError: return "Syntax error";
    case UndefinedHeader: return "Undefined header";
    case ReadOnly: return "Read-only interface";
    case StaleData: return "Data corrupt or stale";
    case QueueOverflow: return "Queue overflow";
    default: return "No error";
    }
}

bool identityFresh(const Cache& cache) {
    const auto& s = cache.snapshot;
    return cache.slowFresh && s.model == 60062 && s.serial &&
           (s.protocolVersion == 7 || s.protocolVersion == 8);
}

void reply(Response& response, const char* text) {
    response.size = strlen(text);
    memcpy(response.bytes, text, response.size);
}

void decimal(Response& response, uint32_t milli) {
    char text[32];
    snprintf(text, sizeof(text), "%lu.%03lu\n",
             static_cast<unsigned long>(milli / 1000), static_cast<unsigned long>(milli % 1000));
    reply(response, text);
}

bool equals(const char* actual, const char* shortName, const char* longName = nullptr) {
    return strcmp(actual, shortName) == 0 || (longName && strcmp(actual, longName) == 0);
}

uint16_t word(const uint8_t* bytes) {
    return uint16_t(uint16_t(bytes[0]) << 8) | bytes[1];
}

void putWord(uint8_t* bytes, uint16_t value) {
    bytes[0] = uint8_t(value >> 8);
    bytes[1] = uint8_t(value);
}

enum class RegisterResult { Ok, Missing, Stale };

enum class Group { Fast, Settings, Slow, Missing };

Group registerGroup(uint16_t reg) {
    switch (reg) {
    case 0: case 1: case 2: case 3: case 4: case 5:
    case 512: case 513: case 515: case 527: case 528:
        return Group::Slow;
    case 8: case 9: case 14: case 516: case 517: case 518:
    case 538: case 539: case 540: case 541: case 542: case 543: case 544: case 545:
        return Group::Settings;
    case 10: case 11: case 12: case 13: case 16: case 17: case 18:
    case 519: case 520: case 521: case 522: case 525:
        return Group::Fast;
    default:
        return Group::Missing;
    }
}

uint16_t legacyProtection(uint8_t protection) {
    switch (protection) {
    case 1: case 6: return 1;
    case 2: case 4: case 5: return 2;
    case 3: return 3;
    default: return 0;
    }
}

RegisterResult readRegister(const Cache& cache, uint16_t reg, uint16_t& result) {
    const Group group = registerGroup(reg);
    const auto& s = cache.snapshot;
    if (group == Group::Missing) return RegisterResult::Missing;
    if (identityFresh(cache) && s.protocolVersion == 7 && reg >= 515) return RegisterResult::Missing;
    if (!identityFresh(cache) ||
        (group == Group::Fast && !cache.fastFresh) ||
        (group == Group::Settings && !cache.settingsFresh))
        return RegisterResult::Stale;
    uint32_t value = 0;
    switch (reg) {
    case 0: value = s.model; break;
    case 1: value = s.serial >> 16; break;
    case 2: value = s.serial & 0xffffu; break;
    case 3: value = s.firmwareVersion; break;
    case 4: value = s.temperatureC < 0; break;
    case 5: value = s.temperatureC < 0 ? uint32_t(-int32_t(s.temperatureC)) : uint32_t(s.temperatureC); break;
    case 8: case 516: value = s.setVoltageMv / 10u; break;
    case 9: case 517: value = s.setCurrentMa; break;
    case 10: case 519: value = s.outputVoltageMv / 10u; break;
    case 11: case 520: value = s.outputCurrentMa; break;
    case 12: case 521: value = (s.outputPowerMw / 10u) >> 16; break;
    case 13: case 522: value = (s.outputPowerMw / 10u) & 0xffffu; break;
    case 14: case 518: value = s.inputVoltageMv / 10u; break;
    case 16: value = legacyProtection(s.protectionState); break;
    case 17: value = s.constantCurrent; break;
    case 18: value = s.outputEnabled; break;
    case 512: value = 0x1234; break;
    case 513: value = s.protocolVersion; break;
    case 515: value = s.firmwareExtension; break;
    case 525: value = s.stateRaw; break;
    case 527: value = static_cast<uint16_t>(s.temperatureC); break;
    case 528:
        if (!s.externalTemperatureRead || !s.externalTemperatureInRange) return RegisterResult::Stale;
        value = static_cast<uint16_t>(s.externalTemperatureC);
        break;
    case 538: value = s.ovpMv / 10u; break;
    case 539: value = s.ocpMa; break;
    case 540: value = (s.oppMw / 10u) >> 16; break;
    case 541: value = (s.oppMw / 10u) & 0xffffu; break;
    case 542: value = s.orpRaw; break;
    case 543: value = s.uvpMv / 10u; break;
    case 544: value = s.ucpMa; break;
    case 545: value = s.ucptRaw; break;
    default: return RegisterResult::Missing;
    }
    if (value > UINT16_MAX) return RegisterResult::Stale;
    result = static_cast<uint16_t>(value);
    return RegisterResult::Ok;
}

void modbusHeader(const uint8_t* request, Response& response, uint16_t length) {
    memcpy(response.bytes, request, 4);
    putWord(response.bytes + 4, length);
    response.bytes[6] = request[6];
    response.size = 6u + length;
}

FeedResult exception(const uint8_t* request, Response& response, uint8_t code) {
    modbusHeader(request, response, 3);
    response.bytes[7] = request[7] | 0x80u;
    response.bytes[8] = code;
    response.error = true;
    return FeedResult::Reply;
}

} // namespace

void ScpiSession::reset() {
    length_ = 0;
    errorHead_ = errorCount_ = 0;
}

void ScpiSession::queue(int16_t code) {
    constexpr size_t capacity = sizeof(errors_) / sizeof(errors_[0]);
    if (errorCount_ == capacity) {
        errors_[(errorHead_ + capacity - 1) % capacity] = QueueOverflow;
        return;
    }
    errors_[(errorHead_ + errorCount_) % capacity] = code;
    ++errorCount_;
}

int16_t ScpiSession::pop() {
    if (!errorCount_) return 0;
    const int16_t code = errors_[errorHead_];
    errorHead_ = (errorHead_ + 1) % (sizeof(errors_) / sizeof(errors_[0]));
    --errorCount_;
    return code;
}

FeedResult ScpiSession::push(uint8_t byte, const Cache& cache, Response& response) {
    response.size = 0;
    response.error = response.stale = false;
    if (byte == '\n') {
        line_[length_] = '\0';
        const FeedResult result = execute(cache, response);
        length_ = 0;
        return result;
    }
    if (length_ == sizeof(line_) - 1 || (byte != '\r' && byte != '\t' && (byte < 32 || byte > 126))) {
        reset();
        response.error = true;
        return FeedResult::Close;
    }
    line_[length_++] = byte >= 'a' && byte <= 'z' ? char(byte - 'a' + 'A') : char(byte);
    return FeedResult::Pending;
}

FeedResult ScpiSession::execute(const Cache& cache, Response& response) {
    char* start = line_;
    while (*start == ' ' || *start == '\t') ++start;
    char* end = line_ + length_;
    if (end > start && end[-1] == '\r') --end;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;
    *end = '\0';
    if (!*start) return FeedResult::Pending;
    const bool query = strchr(start, '?') != nullptr;

    if (strchr(start, ';') || strchr(start, '\r')) {
        queue(SyntaxError);
    } else if (equals(start, "SYST:ERR?", "SYSTEM:ERROR?") || equals(start, "SYST:ERROR?", "SYSTEM:ERR?")) {
        const int16_t code = pop();
        char text[64];
        snprintf(text, sizeof(text), "%d,\"%s\"\n", int(code), description(code));
        reply(response, text);
        return FeedResult::Reply;
    } else {
        const bool idn = equals(start, "*IDN?");
        const bool voltage = equals(start, "MEAS:VOLT?", "MEASURE:VOLTAGE?");
        const bool current = equals(start, "MEAS:CURR?", "MEASURE:CURRENT?");
        const bool power = equals(start, "MEAS:POW?", "MEASURE:POWER?");
        const bool setVoltage = equals(start, "VOLT?", "VOLTAGE?");
        const bool setCurrent = equals(start, "CURR?", "CURRENT?");
        const bool out = equals(start, "OUTP?", "OUTPUT?");
        const bool mode = equals(start, "OUTP:MODE?", "OUTPUT:MODE?");
        if (idn || voltage || current || power || setVoltage || setCurrent || out || mode) {
            if (!identityFresh(cache) ||
                ((voltage || current || power || out || mode) && !cache.fastFresh) ||
                ((setVoltage || setCurrent) && !cache.settingsFresh)) {
                queue(StaleData);
                response.stale = true;
                response.error = true;
                reply(response, "NAN\n");
                return FeedResult::Reply;
            }
            const auto& s = cache.snapshot;
            if (idn) {
                char text[96];
                snprintf(text, sizeof(text), "RidenLink,RD6006,%lu,%.40s\n", static_cast<unsigned long>(s.serial), cache.version ? cache.version : "unknown");
                reply(response, text);
            } else if (voltage) decimal(response, s.outputVoltageMv);
            else if (current) decimal(response, s.outputCurrentMa);
            else if (power) decimal(response, s.outputPowerMw);
            else if (setVoltage) decimal(response, s.setVoltageMv);
            else if (setCurrent) decimal(response, s.setCurrentMa);
            else if (out) reply(response, s.outputEnabled ? "1\n" : "0\n");
            else reply(response, s.protectionState ? "PROT\n" : !s.outputEnabled ? "OFF\n" : s.constantCurrent ? "CC\n" : "CV\n");
            return FeedResult::Reply;
        }
        queue(query ? UndefinedHeader : ReadOnly);
    }
    response.error = true;
    if (query) {
        reply(response, "ERROR\n");
        return FeedResult::Reply;
    }
    return FeedResult::Pending;
}

FeedResult ModbusSession::push(uint8_t byte, const Cache& cache, Response& response) {
    response.size = 0;
    response.error = response.stale = false;
    if (length_ >= sizeof(frame_)) {
        reset();
        response.error = true;
        return FeedResult::Close;
    }
    frame_[length_++] = byte;
    if (length_ == 6) {
        const uint16_t length = word(frame_ + 4);
        if (word(frame_ + 2) != 0 || length < 2 || length > 254) {
            reset();
            response.error = true;
            return FeedResult::Close;
        }
        expected_ = 6u + length;
    }
    if (!expected_ || length_ < expected_) return FeedResult::Pending;
    const FeedResult result = execute(cache, response);
    reset();
    return result;
}

FeedResult ModbusSession::execute(const Cache& cache, Response& response) {
    if (frame_[6] != unit_) return exception(frame_, response, 0x0b);
    if (frame_[7] != 3) return exception(frame_, response, 1);
    if (length_ != 12) return exception(frame_, response, 3);
    const uint16_t first = word(frame_ + 8);
    const uint16_t count = word(frame_ + 10);
    if (!count || count > 125) return exception(frame_, response, 3);
    if (uint32_t(first) + count > 65536u) return exception(frame_, response, 2);
    modbusHeader(frame_, response, uint16_t(3 + 2 * count));
    response.bytes[7] = 3;
    response.bytes[8] = uint8_t(2 * count);
    bool stale = false;
    for (uint16_t i = 0; i < count; ++i) {
        uint16_t value = 0;
        const RegisterResult result = readRegister(cache, uint16_t(first + i), value);
        if (result == RegisterResult::Missing) return exception(frame_, response, 2);
        if (result == RegisterResult::Stale) stale = true;
        putWord(response.bytes + 9 + 2 * i, value);
    }
    if (stale) { response.stale = true; return exception(frame_, response, 4); }
    return FeedResult::Reply;
}

} // namespace lab
