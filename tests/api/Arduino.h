#pragma once
// Host-only substitutes for the Arduino APIs used by main.cpp.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <map>
#include <functional>
#include <string>
#define RIDEN_SIM 1
#define RIDEN_BAUD 0
#define RIDEN_UNIT 1
#define RIDEN_VERSION "host"
#define RIDEN_USER ""
#define RIDEN_API_PASSWORD ""
#define F(x) x
#define PSTR(x) x
using PGM_P = const char*;
constexpr int HTTP_GET = 1, HTTP_PUT = 2, BASIC_AUTH = 1, WL_CONNECTED = 1;
const unsigned char page[] = {0};
uint32_t clockMs;
uint32_t millis() { return clockMs; }
void yield() { ++clockMs; }
void networkBegin() {}
void networkHandle() {}
namespace riden {
void otaBegin(const char*) {}
void otaHandle() {}
bool otaBusy() { return false; }
bool otaReady() { return true; }
}
struct String : std::string {
  using std::string::operator=;
  using std::string::operator+=;
  String() = default;
  explicit String(uint64_t n) : std::string(std::to_string(n)) {}
  String(double n, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, n);
    assign(buf);
  }
  template<class T> void operator+=(T n) { append(std::to_string(n)); }
  void operator+=(const String& s) { append(s); }
};
struct {
  int RSSI() { return -57; }
  bool connected = true;
  int status() { return connected ? WL_CONNECTED : 0; }
} WiFi;
struct {
  int getFreeHeap() { return 24000; }
  int getFreeSketchSpace() { return 1000000; }
  int getHeapFragmentation() { return 1; }
  int getMaxFreeBlockSize() { return 22000; }
  const char* getResetReason() { return "Power on"; }
} ESP;
struct ESP8266WebServer {
  bool allow = false, denied = false;
  std::map<std::string, std::function<void()>> routes;
  explicit ESP8266WebServer(int) {}
  bool persistent=true;
  void keepAlive(bool enabled) { persistent=enabled; }
  void on(const char* path, int, std::function<void()> fn) { routes[path] = fn; }
  void verifyClose() {
    assert(!persistent);
    persistent=true;
  }
  void onNotFound(void(*)()) {}
  bool authenticate(const char*, const char*) { return allow; }
  void requestAuthentication(int, const char*) { denied = true; }
  void sendHeader(const char*, const char*) {}
  int code = 0;
  void send(int status, const char*, const std::string& data) { verifyClose(); code = status; std::cout << data << '\n'; }
  void send_P(int, const char*, const char*, size_t) { verifyClose(); }
  bool chunkedResponseModeStart(int, const char*) { verifyClose(); return true; }
  void sendContent(const std::string& data) { std::cout << data; }
  void chunkedResponseFinalize() { std::cout << '\n'; }
  unsigned starts=0, stops=0, handled=0;
  void handleClient() { ++handled; }
  void begin() { ++starts; }
  void stop() { ++stops; }
};
