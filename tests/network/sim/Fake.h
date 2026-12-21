#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#define F(x) x
using String = std::string;
constexpr int HTTP_GET = 1, HTTP_POST = 2;
constexpr int WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP_STA = 2, WL_CONNECTED = 3;
constexpr uint32_t FS_PHYS_SIZE = 1024 * 1024, FS_PHYS_ADDR = 0,
    FS_PHYS_PAGE = 256, FS_PHYS_BLOCK = 8192;
extern uint32_t nowMs;
inline uint32_t millis() { return nowMs; }
inline void yield() {}

struct IPAddress {
    uint32_t address;
    bool isSet() const { return address != 0; }
    bool operator==(const IPAddress& other) const { return address == other.address; }
};
struct FakeESP {
    bool erased = true, restarted = false;
    bool flashRead(uint32_t, uint32_t* data, size_t count) {
        memset(data, erased ? 0xff : 0, count);
        return true;
    }
    unsigned getChipId() const { return 0x123456; }
    void random(uint8_t* bytes, size_t count) {
        for (size_t i = 0; i < count; ++i) bytes[i] = uint8_t(i + 1);
    }
    void restart() { restarted = true; }
};
extern FakeESP ESP;

struct FakeEEPROM {
    std::vector<uint8_t> bytes;
    unsigned reads = 0;
    void begin(size_t) {}
    template<class T> void get(int, T& record) {
        ++reads;
        if (bytes.size() == sizeof(T)) memcpy(&record, bytes.data(), sizeof(T));
        else memset(&record, 0xff, sizeof(T));
    }
    void end() {}
};
extern FakeEEPROM EEPROM;

struct FakeWiFi {
    int currentMode = WIFI_OFF, link = 0;
    IPAddress ip{0}, setupIP{0xc0a80401};
    String ssid, password, hostName, APname, APpassword;
    unsigned reconnects = 0, connections = 0, scans = 0;
    bool reconnectEnabled = false, APenabled = false;
    void persistent(bool enabled) { assert(!enabled); }
    void setAutoReconnect(bool enabled) { reconnectEnabled = enabled; }
    void disconnect(bool) { link = 0; ip.address = 0; }
    void mode(int value) { currentMode = value; if (value != WIFI_AP_STA) APenabled = false; }
    void hostname(const char* name) { hostName = name; }
    void begin(const char* name, const char* secret) {
        ssid = name;
        password = secret;
        ++connections;
    }
    void reconnect() { ++reconnects; }
    bool softAP(const char* name, const char* secret) {
        APenabled = true;
        APname = name;
        APpassword = secret;
        return true;
    }
    bool acceptsAP(const String& secret) const { return APenabled && APpassword == secret; }
    IPAddress softAPIP() const { return setupIP; }
    IPAddress localIP() const { return ip; }
    int status() const { return link; }
    String SSID() const { return ssid; }
    String SSID(int) const { return "fixture&network"; }
    int scanComplete() const { return 1; }
    void scanNetworks(bool) { ++scans; }
    void scanDelete() {}
    void connect() { link = WL_CONNECTED; ip.address = 0x0a000002; }
};
extern FakeWiFi WiFi;

struct FakeClient {
    IPAddress local{0};
    unsigned flushed = 0;
    bool flush(unsigned timeout) { assert(timeout > 0); ++flushed; return true; }
    IPAddress localIP() const { return local; }
};
struct ESP8266WebServer {
    explicit ESP8266WebServer(int) {}
    std::map<int, std::function<void()>> routes;
    std::map<String, String> args, responseHeaders;
    FakeClient connection;
    int responseCode = 0;
    String response;
    void on(const char*, int method, std::function<void()> handler) { routes[method] = std::move(handler); }
    void begin() {}
    void handleClient() {}
    void sendHeader(const char* key, const char* value) { responseHeaders[key] = value; }
    void send(int code, const char*, const String& body) { responseCode = code; response = body; }
    FakeClient& client() { return connection; }
    bool hasArg(const char* key) { return args.count(key) != 0; }
    String arg(const char* key) { return hasArg(key) ? args[key] : ""; }
    int request(int method, IPAddress local, const std::map<String, String>& values = {}) {
        connection.local = local;
        args = values;
        routes.at(method)();
        return responseCode;
    }
};

namespace littlefs_impl {
struct LittleFSImpl { LittleFSImpl(uint32_t, uint32_t, uint32_t, uint32_t, int) {} };
}
using FSImplPtr = std::unique_ptr<littlefs_impl::LittleFSImpl>;
struct LittleFSConfig { explicit LittleFSConfig(bool enabled) { assert(!enabled); } };
using Bytes = std::vector<uint8_t>;
struct File {
    Bytes* data = nullptr;
    explicit File(Bytes* value = nullptr) : data(value) {}
    explicit operator bool() const { return data != nullptr; }
    size_t size() const { return data->size(); }
    size_t read(uint8_t* value, size_t count) {
        count = std::min(count, data->size());
        memcpy(value, data->data(), count);
        return count;
    }
    size_t write(const uint8_t* value, size_t count) {
        data->assign(value, value + count);
        return count;
    }
    void close() {}
};
struct FS {
    std::map<String, Bytes> files;
    bool mounted = false, failRename = false, failFormat = false;
    unsigned formats = 0;
    explicit FS(FSImplPtr) {}
    void setConfig(LittleFSConfig) {}
    bool begin() { return mounted; }
    bool format() {
        ++formats;
        if (failFormat) return false;
        files.clear();
        ESP.erased = false;
        return mounted = true;
    }
    bool exists(const char* path) { return files.count(path) != 0; }
    bool remove(const char* path) { return files.erase(path) != 0; }
    File open(const char* path, const char* mode) {
        if (*mode == 'r' && !exists(path)) return File();
        return File(&files[path]);
    }
    bool rename(const char* from, const char* to) {
        if (failRename || !exists(from)) return false;
        files[to] = files[from];
        files.erase(from);
        return true;
    }
};
