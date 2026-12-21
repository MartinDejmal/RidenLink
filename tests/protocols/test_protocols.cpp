#include "fixture.h"
#include <assert.h>
#include <string.h>

using namespace lab;
namespace {
FeedResult scpi(ScpiSession& session, const Cache& cache, const char* text, Response& response) {
    FeedResult result = FeedResult::Pending;
    while (*text) result = session.push(uint8_t(*text++), cache, response);
    return result;
}
void expect(ScpiSession& session, const Cache& cache, const char* query, const char* text, bool error = false) {
    Response response{};
    assert(scpi(session, cache, query, response) == FeedResult::Reply);
    assert(response.size == strlen(text));
    assert(memcmp(response.bytes, text, response.size) == 0 && response.error == error);
    assert(!session.pending());
}
FeedResult binary(ModbusSession& session, const Cache& cache, const uint8_t* bytes, size_t count, Response& response) {
    FeedResult result = FeedResult::Pending;
    for (size_t i = 0; i < count; ++i) result = session.push(bytes[i], cache, response);
    return result;
}
void read(ModbusSession& session, const Cache& cache, uint16_t first, uint16_t count, Response& response,
          uint8_t unit = 1, uint8_t fn = 3) {
    const uint8_t request[] = {0xAB, 0xCD, 0, 0, 0, 6, unit, fn,
                               uint8_t(first >> 8), uint8_t(first), uint8_t(count >> 8), uint8_t(count)};
    assert(binary(session, cache, request, 6, response) == FeedResult::Pending && session.pending());
    assert(binary(session, cache, request+6, sizeof(request)-6, response) == FeedResult::Reply);
    assert(!session.pending());
    assert(response.bytes[0] == 0xAB && response.bytes[1] == 0xCD);
    assert(response.bytes[2] == 0 && response.bytes[3] == 0);
    assert(response.bytes[6] == unit && response.bytes[4] == 0);
}
void expectException(const Response& response, uint8_t fn, uint8_t code) {
    assert(response.size == 9 && response.bytes[5] == 3 && response.error);
    assert(response.bytes[7] == (fn | 0x80) && response.bytes[8] == code);
}
uint16_t w(const Response& response, size_t index) {
    return uint16_t(uint16_t(response.bytes[9+2*index]) << 8) | response.bytes[10+2*index];
}
}
int main() {
    Cache cache = fixtureCache();
    ScpiSession a, b;
    Response response{};
    assert(scpi(a, cache, "*ID", response) == FeedResult::Pending && a.pending());
    expect(a, cache, "N?\r\n", "RidenLink,RD6006,305441741,0.9.0-rc1\n");
    expect(a, cache, "  meas:volt? \n", "12.340\n");
    expect(a, cache, "MEAS:CURR?\n", "1.234\n");
    expect(a, cache, "MEAS:POW?\n", "15.230\n");
    expect(a, cache, "VOLT?\n", "12.500\n");
    expect(a, cache, "CURR?\n", "1.500\n");
    expect(a, cache, "OUTP?\n", "1\n");
    expect(a, cache, "OUTP:MODE?\n", "CV\n");
    cache.snapshot.constantCurrent = true;
    expect(a, cache, "OUTP:MODE?\n", "CC\n");
    cache.snapshot.outputEnabled = false;
    expect(a, cache, "OUTP:MODE?\n", "OFF\n");
    cache.snapshot.protectionState = 1;
    expect(a, cache, "OUTP:MODE?\n", "PROT\n");
    assert(scpi(a, cache, "OUTP ON\n", response) == FeedResult::Pending && response.error);
    assert(cache.snapshot.outputEnabled == false);
    expect(b, cache, "SYST:ERR?\n", "0,\"No error\"\n");
    expect(a, cache, "SYST:ERR?\n", "-203,\"Read-only interface\"\n");
    expect(a, cache, "VOLT?;OUTP ON\n", "ERROR\n", true);
    expect(a, cache, "SYST:ERR?\n", "-102,\"Syntax error\"\n");
    expect(a, cache, "BAD?\n", "ERROR\n", true);
    expect(a, cache, "SYST:ERR?\n", "-113,\"Undefined header\"\n");
    cache.fastFresh = false;
    expect(a, cache, "MEAS:CURR?\n", "NAN\n", true);
    expect(a, cache, "VOLT?\n", "12.500\n");
    expect(a, cache, "SYSTEM:ERROR?\n", "-230,\"Data corrupt or stale\"\n");
    cache.fastFresh = true; cache.settingsFresh = false;
    expect(a, cache, "CURR?\n", "NAN\n", true);
    expect(a, cache, "MEAS:POW?\n", "15.230\n");
    expect(a, cache, "SYST:ERR?\n", "-230,\"Data corrupt or stale\"\n");
    cache.slowFresh = false;
    expect(a, cache, "*IDN?\n", "NAN\n", true);
    expect(a, cache, "OUTP?\n", "NAN\n", true);
    a.reset();
    for (int i = 0; i < 10; ++i) assert(scpi(a, cache, "VOLT 1\n", response) == FeedResult::Pending && response.error);
    for (int i = 0; i < 7; ++i) expect(a, cache, "SYST:ERR?\n", "-203,\"Read-only interface\"\n");
    expect(a, cache, "SYST:ERR?\n", "-350,\"Queue overflow\"\n");
    expect(a, cache, "SYST:ERR?\n", "0,\"No error\"\n");
    for (int i = 0; i < 128; ++i) assert(a.push('A', cache, response) == FeedResult::Pending);
    assert(a.push('A', cache, response) == FeedResult::Close && response.error && !a.pending());
    assert(a.push(0, cache, response) == FeedResult::Close && response.error);
    a.reset();
    cache = fixtureCache();
    expect(a, cache, "VOLT?\n", "12.500\n");

    ModbusSession mb;
    read(mb, cache, 0, 6, response);
    assert(response.size == 21 && response.bytes[5] == 15 && response.bytes[7] == 3 && response.bytes[8] == 12);
    assert(!response.error && w(response,0) == 60062 && w(response,1) == 0x1234 && w(response,2) == 0xabcd);
    assert(w(response,3) == 142 && w(response,4) == 1 && w(response,5) == 2);
    read(mb, cache, 8, 7, response);
    assert(!response.error && w(response,0) == 1250 && w(response,1) == 1500 && w(response,2) == 1234);
    assert(w(response,3) == 1234 && w(response,4) == 0 && w(response,5) == 1523 && w(response,6) == 4800);
    read(mb, cache, 515, 8, response);
    assert(!response.error && w(response,0) == 0x7001 && w(response,1) == 1250 && w(response,7) == 1523);
    read(mb, cache, 538, 8, response);
    assert(!response.error && w(response,0) == 6200 && w(response,1) == 6200 && w(response,2) == 0 && w(response,3) == 36000);
    read(mb, cache, 527, 2, response);
    assert(!response.error && w(response,0) == 0xfffe && w(response,1) == 24);
    cache.snapshot.externalTemperatureInRange = false;
    read(mb, cache, 528, 1, response); expectException(response, 3, 4);
    read(mb, cache, 15, 1, response); expectException(response, 3, 2);
    read(mb, cache, 20, 1, response); expectException(response, 3, 2);
    read(mb, cache, 523, 2, response); expectException(response, 3, 2);
    read(mb, cache, 563, 1, response); expectException(response, 3, 2);
    read(mb, cache, 54, 1, response); expectException(response, 3, 2);
    read(mb, cache, 8, 0, response); expectException(response, 3, 3);
    read(mb, cache, 8, 126, response); expectException(response, 3, 3);
    read(mb, cache, 65535, 2, response); expectException(response, 3, 2);
    read(mb, cache, 8, 1, response, 0); expectException(response, 3, 0x0b);
    read(mb, cache, 8, 1, response, 1, 6); expectException(response, 6, 1);
    read(mb, cache, 8, 1, response, 1, 16); expectException(response, 16, 1);
    read(mb, cache, 8, 1, response, 1, 4); expectException(response, 4, 1);
    cache.fastFresh = false;
    read(mb, cache, 8, 7, response); expectException(response, 3, 4);
    read(mb, cache, 8, 2, response); assert(!response.error);
    cache.fastFresh = true; cache.settingsFresh = false;
    read(mb, cache, 519, 4, response); assert(!response.error);
    read(mb, cache, 516, 1, response); expectException(response, 3, 4);
    cache.slowFresh = false;
    read(mb, cache, 519, 1, response); expectException(response, 3, 4);
    cache = fixtureCache();
    cache.snapshot.protocolVersion = 7;
    read(mb, cache, 8, 7, response); assert(!response.error);
    read(mb, cache, 515, 8, response); expectException(response, 3, 2);
    const uint8_t badProtocol[] = {0,0,0,1,0,6};
    assert(binary(mb, cache, badProtocol, sizeof(badProtocol), response) == FeedResult::Close && response.error);
    const uint8_t badLength[] = {0,0,0,0,0,1};
    assert(binary(mb, cache, badLength, sizeof(badLength), response) == FeedResult::Close && response.error);
    const uint8_t overLength[] = {0,0,0,0,0,255};
    assert(binary(mb, cache, overLength, sizeof(overLength), response) == FeedResult::Close && response.error);
    const uint8_t shortRead[] = {0,0,0,0,0,2,1,3};
    assert(binary(mb, cache, shortRead, sizeof(shortRead), response) == FeedResult::Reply);
    expectException(response, 3, 3);
    uint8_t maximal[260]{};
    maximal[5] = 254; maximal[6] = 1; maximal[7] = 0x10;
    assert(binary(mb, cache, maximal, sizeof(maximal), response) == FeedResult::Reply);
    expectException(response, 0x10, 1);
    read(mb, cache, 8, 1, response); assert(!response.error);
}
