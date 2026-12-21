#pragma once
#include <Arduino.h>
#include <ESP8266WebServer.h>
#include <ArduinoJson.h>
#include <bearssl/bearssl.h>

namespace riden {
enum class AccessKind { Anonymous, Invalid, ReadKey, WriteKey, Admin };
struct AccessIdentity {
  uint64_t id = 0;
  AccessKind kind = AccessKind::Anonymous;
  bool canWrite() const { return kind == AccessKind::Admin || kind == AccessKind::WriteKey; }
  bool authenticated() const { return canWrite() || kind == AccessKind::ReadKey; }
};

class Access {
 public:
  explicit Access(ESP8266WebServer& server) : server_(server) {}
  void begin(const char* initialPassword);
  AccessIdentity identity();
  void serviceLogin(bool online);
  uint32_t maxLoginSliceMs() const { return maxSliceMs_; }
  void describeSession(JsonDocument& doc);
  bool requireWrite();
  bool requireAdmin(bool mutation) { return admin(mutation); }
  bool readObject(JsonDocument& input) { return jsonBody(input); }
  bool authorizeUpload(const String& cookie, const String& origin, const String& host,
                       const String& csrf, const String& authorization);
  void setHostname(const char* hostname) { hostname_ = hostname; }
  bool isActive(uint64_t id);
  bool ready() const { return ready_; }
  bool defaultPassword() const { return ready_ && store_.factory; }
  uint32_t generation();

 private:
  static constexpr size_t KeyCount = 8, SessionCount = 4;
  struct Key {
    uint64_t id;
    uint8_t hash[32];
    char name[33];
    uint8_t write;
  };
  struct Store {
    uint32_t magic, version, revision;
    uint8_t salt[16], password[32], factory;
    Key keys[KeyCount];
    uint8_t checksum[32];
  };
  struct Session {
    uint64_t id;
    uint32_t expires;
    uint8_t token[32], csrf[32];
  };
  ESP8266WebServer& server_;
  Store store_{}, scratch_{};  // HTTP handlers run serially. Keep flash staging off the ESP stack.
  Session sessions_[SessionCount]{};
  const char* storageState_ = "partition";
  bool ready_ = false, provisional_ = false;
  const char* initialPassword_ = nullptr;
  uint32_t generation_ = 1, nextLogin_ = 0;
  bool loginLimited_ = false;
  struct PendingLogin {
    WiFiClient client;
    br_hmac_key_context key{};
    uint8_t block[32]{}, hash[32]{};
    uint32_t rounds = 0, started = 0, revision = 0;
    uint64_t previous = 0;
  } pending_;
  uint32_t maxSliceMs_ = 0;
  void finishLogin();
  bool replyLogin(const char* status, const String& body, const String& cookie = String());

  bool load();
  bool initialize();
  bool persist(Store& candidate);
  bool readSlot(const char* path, Store& value);
  bool writeSlot(const char* path, Store& value);
  void lock();
  bool ensureReady();
  void expire();
  uint64_t newId();
  Session* findSession(uint64_t id);
  const char* hostname_ = "ridenlink";
  bool sameOrigin(bool required);
  bool validOrigin(String host, String origin, bool required);
  bool admin(bool mutation);
  bool csrfValid(uint64_t id);
  bool jsonBody(JsonDocument& input);
  void sendJson(int status, JsonDocument& doc);
  bool error(int status, const char* code);
  void sessionInfo();
  void login();
  void logout();
  void password();
  void listKeys();
  void createKey();
  void deleteKey();
};
}  // namespace riden
