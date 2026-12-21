#include "ClockService.h"
#include <ESP8266WiFi.h>
#include <coredecls.h>
#include <sys/time.h>
#include <cassert>
#include <cstdlib>
#include <ctime>
#include <utility>

namespace {
uint32_t nowMs = 0;
time_t wall = 0;
BoolCB callback;
bool running = true, dhcp = true, storage = true, persisted = false;
unsigned starts = 0, stores = 0;
const char* servers[3] = {"dhcp.example", "alternate.example", nullptr};
String savedServer, savedZone;

void contains(const String& result, const char* text) {
  assert(result.find(text) != String::npos);
}
void elapsed(uint32_t ms) { nowMs += ms; riden::clockTick(); }
void ntp(time_t seconds) { wall = seconds; callback(true); }
}

FakeWiFi WiFi;
uint32_t millis() { return nowMs; }
void setTZ(const char* zone) { setenv("TZ", zone, 1); tzset(); }
void settimeofday_cb(BoolCB cb) { callback = std::move(cb); }
extern "C" time_t time(time_t* out) noexcept {
  if (out) *out = wall;
  return wall;
}
extern "C" int settimeofday(const timeval* value, const struct timezone*) noexcept {
  wall = value->tv_sec;
  callback(false);
  return 0;
}
void sntp_stop() { running = false; }
void sntp_servermode_dhcp(int enabled) { dhcp = enabled; }
void sntp_setserver(unsigned index, const void* address) { assert(!address); servers[index] = nullptr; }
void sntp_setservername(unsigned index, const char* server) { servers[index] = server; }
void sntp_init() { running = true; ++starts; }
bool loadClockConfig(String& server, String& zone) {
  server = savedServer; zone = savedZone;
  return persisted;
}
bool storeClockConfig(const String& server, const String& zone) {
  if (!storage) return false;
  ++stores; savedServer = server; savedZone = zone; persisted = true;
  return true;
}

int main(int argc, char**) {
  using namespace riden;
  if (argc > 1) {
    savedServer = "time.example"; savedZone = "Europe/Prague"; persisted = true;
    clockBegin(); clockTick();
    contains(clockJson(), "\"configPersistent\":true");
    assert(running && !dhcp && starts == 1 && stores == 0);
    return 0;
  }
  clockBegin(); clockTick();
  assert(!running && !dhcp && starts == 0);
  contains(clockJson(), "\"source\":\"uptime\",\"utc\":null");
  ntp(1774746000); // unsolicited callback must not establish time
  contains(clockJson(), "\"utc\":null");
  assert(!clockConfigure("bad\"server", "UTC"));
  assert(!clockConfigure("time.example", "Europe/London"));
  assert(!clockConfigure("-bad.example", "UTC"));
  assert(!clockConfigure("bad..example", "UTC"));
  storage = false;
  assert(!clockConfigure("time.example", "Europe/Prague"));
  assert(starts == 0);
  storage = true;
  assert(clockConfigure("time.example", "Europe/Prague"));
  assert(stores == 1 && starts == 1 && running && !dhcp);
  assert(std::string(servers[0]) == "time.example" && !servers[1] && !servers[2]);
  assert(clockConfigure("time.example", "Europe/Prague") && stores == 1 && starts == 1);
  contains(clockJson(), "\"ntpStatus\":\"waiting\"");
  assert(!clockSetUtc(1));
  assert(clockSetUtc(1774745999)); // Prague spring forward 2026-03-29
  contains(clockJson(), "\"local\":\"2026-03-29T01:59:59+01:00\"");
  elapsed(1000);
  contains(clockJson(), "\"local\":\"2026-03-29T03:00:00+02:00\"");
  ntp(1792890000); // Prague autumn fallback 2026-10-25 01:00 UTC
  contains(clockJson(), "\"source\":\"ntp\"");
  contains(clockJson(), "\"local\":\"2026-10-25T02:00:00+01:00\"");
  contains(clockJson(), "\"ntpStatus\":\"synchronized\"");
  WiFi.link = 0; elapsed(7200000);
  assert(!running);
  contains(clockJson(), "\"ntpStatus\":\"stale\"");
  contains(clockJson(), "\"syncAgeSeconds\":7200");
  WiFi.link = WL_CONNECTED; clockTick();
  assert(starts == 2);
  assert(clockConfigure("", "UTC"));
  assert(!running);
  contains(clockJson(), "\"ntpStatus\":\"disabled\"");
  const auto before = nowMs;
  elapsed(UINT32_MAX - before - 1000);
  elapsed(2000);
  contains(clockJson(), "\"uptimeMs\":4294968295");
  assert(clockSetUtc(1792890000));
  contains(clockJson(), "\"local\":\"2026-10-25T01:00:00+00:00\"");
}
