#include "ClockService.h"
#include <ESP8266WiFi.h>
#include <coredecls.h>
#include <lwip/apps/sntp.h>
#include <time.h>
#include <sys/time.h>

extern bool loadClockConfig(String& server, String& zone);
extern bool storeClockConfig(const String& server, const String& zone);

namespace riden {
namespace {
constexpr uint32_t MinUtc = 946684800; // 2000-01-01
constexpr uint32_t MaxUtc = 4102444799; // 2099-12-31
constexpr uint64_t StaleSeconds = 2 * 60 * 60;
String ntpServer, timeZone = "UTC";
char serverName[128]{}; // lwIP retains the hostname pointer
bool running = false, persistent = false, ntpReceived = false;
uint32_t lastTick = 0, utcAnchor = 0;
uint64_t uptimeMs = 0, syncAtMs = 0, ntpAtMs = 0;
const char* source = "uptime";

bool validZone(const String& zone) {
  return zone == "UTC" || zone == "Europe/Prague";
}

bool validServer(const String& server) {
  if (!server.length()) return true; // explicit opt-out
  if (server.length() >= sizeof(serverName)) return false;
  size_t labelLength = 0;
  char previous = 0;
  for (size_t i = 0; i < server.length(); ++i) {
    const char c = server[i];
    if (c == '.') {
      if (!labelLength || previous == '-') return false;
      labelLength = 0;
    } else {
      const bool alphanumeric = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9');
      if (!alphanumeric && !(c == '-' && labelLength)) return false;
      if (++labelLength > 63) return false;
    }
    previous = c;
  }
  return labelLength && previous != '-';
}

void updateUptime() {
  const uint32_t now = millis();
  uptimeMs += uint32_t(now - lastTick);
  lastTick = now;
}

void stopNtp() {
  sntp_stop();
  sntp_servermode_dhcp(0);
  running = false;
}

void apply(const String& server, const String& zone) {
  if (ntpServer != server) {
    stopNtp();
    ntpReceived = false;
  }
  ntpServer = server;
  timeZone = zone;
  setTZ(zone == "UTC" ? "UTC0" : "CET-1CEST,M3.5.0/2,M10.5.0/3");
}

bool validUtc(uint64_t value) {
  return value >= MinUtc && value <= MaxUtc;
}

void anchor(uint32_t seconds, const char* origin) {
  updateUptime();
  utcAnchor = seconds;
  syncAtMs = uptimeMs;
  source = origin;
}

void onTime(bool fromNtp) {
  if (!fromNtp || !running || !ntpServer.length()) return;
  const time_t seconds = time(nullptr);
  if (!validUtc(static_cast<uint64_t>(seconds))) return;
  anchor(static_cast<uint32_t>(seconds), "ntp");
  ntpReceived = true;
  ntpAtMs = uptimeMs;
}
}

void clockBegin() {
  lastTick = millis();
  uptimeMs = lastTick;
  stopNtp();
  settimeofday_cb(BoolCB(onTime));
  String server, zone;
  if (loadClockConfig(server, zone) && validServer(server) && validZone(zone)) {
    apply(server, zone);
    persistent = true;
  } else {
    apply("", "UTC");
  }
}

void clockTick() {
  updateUptime();
  const bool wanted = ntpServer.length() && WiFi.status() == WL_CONNECTED;
  if (wanted && !running) {
    sntp_servermode_dhcp(0);
    ntpServer.toCharArray(serverName, sizeof(serverName));
    // Remove any DHCP-provided addresses and all secondary servers. The
    // configured endpoint is the only server to which SNTP may send requests.
    for (unsigned i = 0; i < SNTP_MAX_SERVERS; ++i) sntp_setserver(i, nullptr);
    sntp_setservername(0, serverName);
    sntp_init();
    running = true;
  } else if (!wanted && running) {
    stopNtp();
  }
}

bool clockConfigure(const String& server, const String& zone) {
  if (!validServer(server) || !validZone(zone)) return false;
  if ((!persistent || ntpServer != server || timeZone != zone) && !storeClockConfig(server, zone)) return false;
  persistent = true;
  apply(server, zone);
  clockTick();
  return true;
}

bool clockSetUtc(uint32_t seconds) {
  if (!validUtc(seconds)) return false;
  timeval value{static_cast<time_t>(seconds), 0};
  if (settimeofday(&value, nullptr)) return false;
  anchor(seconds, "pc");
  return true;
}

String clockJson() {
  updateUptime();
  const uint64_t ageSeconds = (uptimeMs - syncAtMs) / 1000;
  const uint64_t utc = utcAnchor ? uint64_t(utcAnchor) + ageSeconds : 0;
  const bool known = validUtc(utc);
  const char* status = !ntpServer.length() ? "disabled" : !ntpReceived ? "waiting" :
      (uptimeMs - ntpAtMs) / 1000 >= StaleSeconds ? "stale" : "synchronized";
  String out;
  out.reserve(360);
  out += F("{\"ntpServer\":\""); out += ntpServer;
  out += F("\",\"timeZone\":\""); out += timeZone;
  out += F("\",\"ntpEnabled\":"); out += ntpServer.length() ? "true" : "false";
  out += F(",\"ntpStatus\":\""); out += status;
  out += F("\",\"source\":\""); out += known ? source : "uptime";
  out += F("\",\"utc\":"); out += known ? String(static_cast<uint32_t>(utc)) : String("null");
  out += F(",\"local\":");
  if (known) {
    const time_t seconds = static_cast<time_t>(utc);
    struct tm local{};
    char date[24];
    if (localtime_r(&seconds, &local) && strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local)) {
      out += '"'; out += date;
      out += timeZone == "UTC" ? "+00:00" : local.tm_isdst > 0 ? "+02:00" : "+01:00";
      out += '"';
    } else out += F("null");
  } else out += F("null");
  out += F(",\"uptimeMs\":"); out += String(static_cast<unsigned long long>(uptimeMs));
  out += F(",\"syncAgeSeconds\":"); out += known ? String(static_cast<unsigned long long>(ageSeconds)) : String("null");
  out += F(",\"configPersistent\":"); out += persistent ? "true" : "false";
  out += '}';
  return out;
}
}
