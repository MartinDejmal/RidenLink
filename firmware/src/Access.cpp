#include "Access.h"
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <flash_hal.h>
#include <bearssl/bearssl.h>
#include <stddef.h>

namespace riden {
namespace {
// A dedicated 64 KiB volume inside the reserved 4M/1M FS area. Never
// auto-format the whole partition (which may contain unrelated legacy data).
constexpr uint32_t volumeSize = 64 * 1024;
const uint32_t volumeAddress = FS_PHYS_ADDR + 512 * 1024;
FS authFS(FSImplPtr(new littlefs_impl::LittleFSImpl(
    volumeAddress,volumeSize,FS_PHYS_PAGE,FS_PHYS_BLOCK,3)));
constexpr uint32_t Magic = 0x524C4132, Version = 1;
constexpr uint32_t Lifetime = 4UL * 60 * 60 * 1000;
constexpr char Cookie[] = "riden_session";
constexpr char SlotA[] = "/access-a", SlotB[] = "/access-b", Temp[] = "/access-tmp";

void digest(const void* data, size_t size, uint8_t* result) {
  br_sha256_context ctx;
  br_sha256_init(&ctx);
  br_sha256_update(&ctx, data, size);
  br_sha256_out(&ctx, result);
}
bool equal(const uint8_t* a, const uint8_t* b, size_t count) {
  volatile uint8_t difference = 0;
  for (size_t i = 0; i < count; ++i) difference |= a[i] ^ b[i];
  return difference == 0;
}
// The same PBKDF2-HMAC-SHA256 block and iteration count for every credential.
constexpr uint32_t Rounds = 10000;
void firstRound(const char* password, const uint8_t* salt, br_hmac_key_context& key,
                uint8_t* block, uint8_t* hash) {
  br_hmac_key_init(&key, &br_sha256_vtable, password, strlen(password));
  br_hmac_context ctx;
  const uint8_t index[] = {0, 0, 0, 1};
  br_hmac_init(&ctx, &key, 32);
  br_hmac_update(&ctx, salt, 16);
  br_hmac_update(&ctx, index, sizeof(index));
  br_hmac_out(&ctx, block);
  memcpy(hash, block, 32);
}
void nextRound(const br_hmac_key_context& key, uint8_t* block, uint8_t* hash) {
  br_hmac_context ctx;
  br_hmac_init(&ctx, &key, 32);
  br_hmac_update(&ctx, block, 32);
  br_hmac_out(&ctx, block);
  for (size_t j = 0; j < 32; ++j) hash[j] ^= block[j];
}
void passwordHash(const char* password, const uint8_t* salt, uint8_t* hash) {
  br_hmac_key_context key;
  uint8_t block[32];
  firstRound(password, salt, key, block, hash);
  for (uint32_t i = 1; i < Rounds; ++i) {
    nextRound(key, block, hash);
    if (!(i % 64)) yield();
  }
}
String hex(const uint8_t* bytes, size_t size) {
  static constexpr char symbols[] = "0123456789abcdef";
  String result;
  result.reserve(size * 2);
  for (size_t i = 0; i < size; i++) {
    result += symbols[bytes[i] >> 4];
    result += symbols[bytes[i] & 15];
  }
  return result;
}
int nibble(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  return -1;
}
bool decode(const String& token, uint8_t* bytes, size_t size) {
  if (token.length() != size * 2) return false;
  for (size_t i = 0; i < size; ++i) {
    const int a = nibble(token[2*i]), b = nibble(token[2*i+1]);
    if (a < 0 || b < 0) return false;
    bytes[i] = (a << 4) | b;
  }
  return true;
}
String idText(uint64_t id) {
  char value[17];
  snprintf(value, sizeof(value), "%08lx%08lx", (unsigned long)(id >> 32), (unsigned long)(id & 0xFFFFFFFF));
  return value;
}
String cookieValue(const String& header) {
  unsigned start = 0;
  String token, prefix = String(Cookie) + "=";
  bool found = false;
  while (start < header.length()) {
    int end = header.indexOf(';', start);
    if (end < 0) end = header.length();
    String entry = header.substring(start, end);
    entry.trim();
    if (entry.startsWith(prefix)) {
      if (found) return "!";
      token = entry.substring(prefix.length());
      if (!token.length()) return "!";
      found = true;
    }
    start = end + 1;
  }
  return token;
}
bool erasedFilesystem() {
  uint32_t block[128];
  for (uint32_t offset = 0; offset < volumeSize; offset += sizeof(block)) {
    if (!ESP.flashRead(volumeAddress + offset, block, sizeof(block))) return false;
    for (uint32_t value : block) if (value != UINT32_MAX) return false;
    yield();
  }
  return true;
}
const char* kindName(AccessKind kind) {
  switch (kind) {
    case AccessKind::Admin: return "admin";
    case AccessKind::ReadKey: return "read";
    case AccessKind::WriteKey: return "write";
    case AccessKind::Invalid: return "invalid";
    default: return "anonymous";
  }
}
} // namespace

void Access::begin(const char* initialPassword) {
  initialPassword_ = initialPassword;
  const char* headers[] = {"Cookie", "Origin", "X-CSRF-Token", "Content-Type"};
  server_.collectHeaders(headers, sizeof(headers)/sizeof(headers[0]));
  server_.on("/api/v1/auth/session", HTTP_GET, [this]() { sessionInfo(); });
  server_.on("/api/v1/auth/login", HTTP_POST, [this]() { login(); });
  server_.on("/api/v1/auth/logout", HTTP_POST, [this]() { logout(); });
  server_.on("/api/v1/auth/password", HTTP_POST, [this]() { password(); });
  server_.on("/api/v1/auth/keys", HTTP_GET, [this]() { listKeys(); });
  server_.on("/api/v1/auth/keys", HTTP_POST, [this]() { createKey(); });
  server_.on("/api/v1/auth/keys", HTTP_DELETE, [this]() { deleteKey(); });
  if (FS_PHYS_SIZE < 512 * 1024 + volumeSize) return;
  authFS.setConfig(LittleFSConfig(false));
  if (authFS.begin()) {
    ready_ = load();
    storageState_ = ready_ ? "ok" : "invalid_slots";
  } else {
    provisional_ = erasedFilesystem();
    storageState_ = provisional_ ? "empty" : "occupied";
  }
  if (provisional_ && WiFi.getMode() != WIFI_OFF) initialize();
}

bool Access::initialize() {
  if (!provisional_ || WiFi.getMode() == WIFI_OFF) return false;
  provisional_ = false;
  if (!initialPassword_ || !*initialPassword_ || strlen(initialPassword_) > 128) return false;
  storageState_ = "format_failed";
  if (!authFS.format() || !authFS.begin()) return false;
  storageState_ = "commit_failed";
  Store& first = scratch_;
  first = {};
  first.magic = Magic;
  first.version = Version;
  first.factory = 1;
  ESP.random(first.salt, sizeof(first.salt));
  passwordHash(initialPassword_, first.salt, first.password);
  return persist(first);
}

bool Access::ensureReady() {
  return ready_ || (provisional_ && initialize());
}

bool Access::readSlot(const char* path, Store& value) {
  File file = authFS.open(path, "r");
  if (!file || file.size() != sizeof(value) || file.read(reinterpret_cast<uint8_t*>(&value), sizeof(value)) != sizeof(value)) return false;
  uint8_t hash[32];
  digest(&value, offsetof(Store, checksum), hash);
  if (value.magic != Magic || value.version != Version || !value.revision || value.factory > 1 || !equal(hash, value.checksum, sizeof(hash))) return false;
  for (size_t i = 0; i < KeyCount; ++i) {
    const auto& key = value.keys[i];
    if (!key.id) continue;
    if (!key.name[0] || key.name[32] || key.write > 1) return false;
    for (size_t j = 0; j < i; ++j) if (key.id == value.keys[j].id) return false;
  }
  return true;
}

bool Access::load() {
  Store& a = scratch_;
  static Store b;
  // An unreadable slot can contain a more recent revocation. Fail closed.
  if (!readSlot(SlotA, a) || !readSlot(SlotB, b)) return false;
  if (a.revision == b.revision && !equal(a.checksum, b.checksum, sizeof(a.checksum))) return false;
  if (a.revision > b.revision && a.revision - b.revision != 1) return false;
  if (b.revision > a.revision && b.revision - a.revision != 1) return false;
  store_ = a.revision >= b.revision ? a : b;
  // Repair a coherent update interrupted between committing the two slots.
  if (a.revision != b.revision) return writeSlot(a.revision < b.revision ? SlotA : SlotB, store_);
  return true;
}

bool Access::writeSlot(const char* path, Store& value) {
  File file = authFS.open(Temp, "w");
  if (!file) return false;
  const bool written = file.write(reinterpret_cast<const uint8_t*>(&value), sizeof(value)) == sizeof(value);
  file.close();
  static Store verify;
  if (!written || !readSlot(Temp, verify) || !equal(value.checksum, verify.checksum, sizeof(value.checksum))) return false;
  if (!authFS.rename(Temp, path)) return false;
  return readSlot(path, verify) && equal(value.checksum, verify.checksum, sizeof(value.checksum));
}

bool Access::persist(Store& candidate) {
  if (store_.revision == UINT32_MAX) { lock(); return false; }
  candidate.revision = store_.revision + 1;
  digest(&candidate, offsetof(Store, checksum), candidate.checksum);
  if (!writeSlot(SlotA, candidate) || !writeSlot(SlotB, candidate)) { lock(); return false; }
  store_ = candidate;
  ready_ = true;
  storageState_ = "ok";
  return true;
}

void Access::lock() {
  ready_ = false;
  storageState_ = "locked";
  memset(sessions_, 0, sizeof(sessions_));
  ++generation_;
}
void Access::expire() {
  for (auto& session : sessions_) {
    if (session.id && int32_t(millis() - session.expires) >= 0) {
      session = {};
      ++generation_;
    }
  }
}
uint32_t Access::generation() { expire(); return generation_; }
Access::Session* Access::findSession(uint64_t id) {
  expire();
  for (auto& session : sessions_) if (id && session.id == id) return &session;
  return nullptr;
}
bool Access::isActive(uint64_t id) {
  if (!ready_ || !id) return false;
  if (findSession(id)) return true;
  for (const auto& key : store_.keys) if (key.id == id && key.write) return true;
  return false;
}
uint64_t Access::newId() {
  uint64_t id;
  bool collision;
  do {
    ESP.random(reinterpret_cast<uint8_t*>(&id), sizeof(id));
    collision = !id || findSession(id);
    for (const auto& key : store_.keys) if (key.id == id) collision = true;
  } while (collision);
  return id;
}

// Browsers can keep sending pre-rc2 Basic credentials for the life of a tab.
// They have no authority. A real bearer token must never mix with cookies.
static String currentAuthorization(ESP8266WebServer& server) {
  String value = server.header("Authorization");
  if (value.substring(0, 6).equalsIgnoreCase("Basic ") && value.indexOf(',') < 0) return String();
  return value;
}

AccessIdentity Access::identity() {
  expire();
  const String bearer = currentAuthorization(server_);
  const String cookie = cookieValue(server_.header("Cookie"));
  if (!bearer.length() && !cookie.length()) return {};
  if (!ensureReady() || (bearer.length() && server_.hasHeader("Cookie"))) return {0, AccessKind::Invalid};
  uint8_t token[32];
  if (bearer.length()) {
    if (!bearer.startsWith("Bearer ") || !decode(bearer.substring(7), token, sizeof(token))) return {0, AccessKind::Invalid};
    uint8_t hash[32];
    digest(token, sizeof(token), hash);
    for (const auto& key : store_.keys) if (key.id && equal(hash, key.hash, sizeof(hash))) return {key.id, key.write ? AccessKind::WriteKey : AccessKind::ReadKey};
  } else if (decode(cookie, token, sizeof(token))) {
    for (const auto& session : sessions_) if (session.id && equal(token, session.token, sizeof(token))) return {session.id, AccessKind::Admin};
  }
  return {0, AccessKind::Invalid};
}

bool Access::sameOrigin(bool required) {
  return validOrigin(server_.hostHeader(), server_.header("Origin"), required);
}
bool Access::authorizeUpload(const String& cookie, const String& origin, const String& host,
                             const String& csrf, const String& authorization) {
  // The upload hook runs before ESP8266WebServer parses headers. Never reuse
  // request state from the previous connection or accept a bearer credential.
  if (!ready_ || authorization.length() || !validOrigin(host, origin, true)) return false;
  uint8_t token[32], proof[32];
  if (!decode(cookieValue(cookie), token, sizeof(token)) || !decode(csrf, proof, sizeof(proof))) return false;
  expire();
  for (const auto& s : sessions_) {
    if (s.id && equal(token, s.token, sizeof(token)) && equal(proof, s.csrf, sizeof(proof))) return true;
  }
  return false;
}
bool Access::validOrigin(String host, String origin, bool required) {
  host.toLowerCase();
  if (host.endsWith(":80")) host.remove(host.length() - 3);
  const String ip = WiFi.localIP().toString();
  if (host != ip && host != hostname_ && host != String(hostname_) + ".local") return false;
  if (origin.endsWith(":80")) origin.remove(origin.length() - 3);
  return (!required && !origin.length()) || origin == "http://" + host;
}
bool Access::csrfValid(uint64_t id) {
  Session* session = findSession(id);
  uint8_t token[32];
  return session && decode(server_.header("X-CSRF-Token"), token, sizeof(token)) && equal(token, session->csrf, sizeof(token));
}
bool Access::requireWrite() {
  ensureReady();
  const auto access = identity();
  if (!access.authenticated()) return error(401, "authentication_required");
  if (!access.canWrite()) return error(403, "write_required");
  if (access.kind == AccessKind::Admin && (!sameOrigin(true) || !csrfValid(access.id))) return error(403, "csrf_or_origin");
  return true;
}
bool Access::admin(bool mutation) {
  ensureReady();
  const auto access = identity();
  if (!access.authenticated()) return error(401, "authentication_required");
  if (access.kind != AccessKind::Admin) return error(403, "admin_required");
  if (!sameOrigin(mutation) || (mutation && !csrfValid(access.id))) return error(403, "csrf_or_origin");
  return true;
}

bool Access::jsonBody(JsonDocument& input) {
  const String contentType = server_.header("Content-Type");
  const String body = server_.arg("plain");
  if (!contentType.startsWith("application/json") || body.length() > 1024 || deserializeJson(input, body) || !input.is<JsonObject>()) return error(400, "invalid_json");
  return true;
}
void Access::sendJson(int status, JsonDocument& doc) {
  String body;
  serializeJson(doc, body);
  server_.keepAlive(false);
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(status, "application/json", body);
}
bool Access::error(int status, const char* code) {
  StaticJsonDocument<96> doc;
  doc["error"] = code;
  sendJson(status, doc);
  return false;
}

void Access::sessionInfo() {
  DynamicJsonDocument doc(512);
  describeSession(doc);
  sendJson(200, doc);
}

void Access::describeSession(JsonDocument& doc) {
  ensureReady();
  const auto access = identity();
  doc["identity"] = kindName(access.kind);
  doc["authenticated"] = access.authenticated();
  doc["can_write"] = access.canWrite();
  doc["can_manage"] = access.kind == AccessKind::Admin;
  doc["default_password"] = defaultPassword();
  doc["storage_ready"] = ready_;
  doc["storage_state"] = storageState_;
  doc["id"] = access.id ? idText(access.id) : String();
  if (access.kind == AccessKind::Admin && sameOrigin(false)) {
    if (auto* session = findSession(access.id)) doc["csrf"] = hex(session->csrf, sizeof(session->csrf));
  }
}

void Access::login() {
  if (!sameOrigin(true)) { error(403, "origin_mismatch"); return; }
  if (currentAuthorization(server_).length()) { error(403, "unexpected_authorization"); return; }
  if (!ensureReady()) { error(503, "storage_locked"); return; }
  if (pending_.rounds || (loginLimited_ && int32_t(millis() - nextLogin_) < 0)) {
    error(429, "login_rate_limited"); return;
  }
  loginLimited_ = true;
  nextLogin_ = millis() + 3000;
  StaticJsonDocument<320> input;
  if (!jsonBody(input)) return;
  const char* password = input["password"] | "";
  if (!*password || strlen(password) > 128) { error(401, "invalid_password"); return; }
  const auto previous = identity();
  pending_.previous = previous.kind == AccessKind::Admin ? previous.id : 0;
  pending_.revision = store_.revision;
  pending_.started = millis();
  firstRound(password, store_.salt, pending_.key, pending_.block, pending_.hash);
  pending_.rounds = 1;
  // Retain just this TCP connection. The server may immediately accept other
  // clients. Never consult its mutable headers or send through it on completion.
  server_.keepAlive(false);
  pending_.client = server_.client();
  server_.client() = WiFiClient();
}

void Access::serviceLogin(bool online) {
  if (!pending_.rounds) return;
  const uint32_t start = millis();
  if (online && pending_.client.connected() && start - pending_.started < 7000) {
    if (!ready_ || store_.revision != pending_.revision) {
      replyLogin("409 Conflict", "{\"error\":\"storage_changed\"}");
    } else {
      for (unsigned n = 0; n < 24 && pending_.rounds < Rounds; ++n) {
        nextRound(pending_.key, pending_.block, pending_.hash);
        ++pending_.rounds;
      }
      const uint32_t duration = millis() - start;
      if (duration > maxSliceMs_) maxSliceMs_ = duration;
      if (pending_.rounds < Rounds) return;
      finishLogin();
    }
  }
  pending_.client.stop(50);
  pending_ = PendingLogin{};
}

bool Access::replyLogin(const char* status, const String& body, const String& cookie) {
  String response;
  if (!response.reserve(170 + body.length() + cookie.length())) return false;
  response = "HTTP/1.1 ";
  response += status;
  response += "\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n";
  if (cookie.length()) {
    response += "Set-Cookie: ";
    response += cookie;
    response += "\r\n";
  }
  char length[32];
  snprintf(length, sizeof(length), "Content-Length: %u\r\n\r\n", unsigned(body.length()));
  response += length;
  response += body;
  pending_.client.setTimeout(150);
  return pending_.client.write(reinterpret_cast<const uint8_t*>(response.c_str()), response.length()) == response.length();
}

void Access::finishLogin() {
  if (!equal(pending_.hash, store_.password, sizeof(pending_.hash))) {
    replyLogin("401 Unauthorized", "{\"error\":\"invalid_password\"}"); return;
  }
  Session* slot = findSession(pending_.previous);
  if (pending_.previous && !slot) {
    replyLogin("409 Conflict", "{\"error\":\"session_changed\"}"); return;
  }
  if (!slot) for (auto& session : sessions_) if (!session.id) { slot = &session; break; }
  if (!slot) { replyLogin("429 Too Many Requests", "{\"error\":\"session_limit\"}"); return; }
  const Session original = *slot;
  slot->id = newId();
  slot->expires = millis() + Lifetime;
  ESP.random(slot->token, sizeof(slot->token));
  ESP.random(slot->csrf, sizeof(slot->csrf));
  ++generation_;
  const String cookie = String(Cookie) + "=" + hex(slot->token, sizeof(slot->token)) + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=14400";
  DynamicJsonDocument doc(512);
  doc["identity"] = "admin";
  doc["authenticated"] = true;
  doc["can_write"] = true;
  doc["can_manage"] = true;
  doc["storage_ready"] = true;
  doc["default_password"] = defaultPassword();
  doc["id"] = idText(slot->id);
  doc["csrf"] = hex(slot->csrf, sizeof(slot->csrf));
  String body;
  serializeJson(doc, body);
  if (doc.overflowed() || !body.length() || !replyLogin("200 OK", body, cookie)) *slot = original;
}

void Access::logout() {
  if (!admin(true)) return;
  if (auto* slot = findSession(identity().id)) *slot = {};
  ++generation_;
  server_.sendHeader("Set-Cookie", String(Cookie) + "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
  StaticJsonDocument<64> doc;
  doc["ok"] = true;
  sendJson(200, doc);
}

void Access::password() {
  if (!admin(true)) return;
  DynamicJsonDocument input(512);
  if (!jsonBody(input)) return;
  const char* current = input["current_password"] | "";
  const char* next = input["new_password"] | "";
  if (!*current || strlen(current) > 128 || strlen(next) < 8 || strlen(next) > 128 || !strcmp(current, next) || !strcmp(next, initialPassword_)) { error(400, "invalid_password_change"); return; }
  uint8_t hash[32];
  passwordHash(current, store_.salt, hash);
  if (!equal(hash, store_.password, sizeof(hash))) { error(401, "invalid_password"); return; }
  Store& candidate = scratch_;
  candidate = store_;
  ESP.random(candidate.salt, sizeof(candidate.salt));
  passwordHash(next, candidate.salt, candidate.password);
  candidate.factory = 0;
  if (!persist(candidate)) { error(503, "storage_locked"); return; }
  memset(sessions_, 0, sizeof(sessions_));
  ++generation_;
  server_.sendHeader("Set-Cookie", String(Cookie) + "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
  StaticJsonDocument<64> doc;
  doc["ok"] = true;
  sendJson(200, doc);
}

void Access::listKeys() {
  if (!admin(false)) return;
  DynamicJsonDocument doc(2048);
  JsonArray keys = doc.createNestedArray("keys");
  for (const auto& key : store_.keys) {
    if (!key.id) continue;
    JsonObject item = keys.createNestedObject();
    item["id"] = idText(key.id);
    item["name"] = key.name;
    item["scope"] = key.write ? "write" : "read";
  }
  sendJson(200, doc);
}

void Access::createKey() {
  if (!admin(true)) return;
  StaticJsonDocument<256> input;
  if (!jsonBody(input)) return;
  const char* name = input["name"] | "";
  const char* scope = input["scope"] | "";
  if (!*name || strlen(name) > 32 || (strcmp(scope, "read") && strcmp(scope, "write"))) { error(400, "invalid_key_parameters"); return; }
  for (const char* p = name; *p; ++p) if (static_cast<uint8_t>(*p) < 32 || *p == 127) { error(400, "invalid_key_parameters"); return; }
  Store& candidate = scratch_;
  candidate = store_;
  Key* slot = nullptr;
  for (auto& key : candidate.keys) if (!key.id) { slot = &key; break; }
  if (!slot) { error(409, "key_limit"); return; }
  slot->id = newId();
  strcpy(slot->name, name);
  slot->write = !strcmp(scope, "write");
  uint8_t token[32];
  ESP.random(token, sizeof(token));
  digest(token, sizeof(token), slot->hash);
  if (!persist(candidate)) { error(503, "storage_locked"); return; }
  ++generation_;
  DynamicJsonDocument doc(384);
  doc["id"] = idText(slot->id);
  doc["name"] = slot->name;
  doc["scope"] = scope;
  doc["key"] = hex(token, sizeof(token));
  sendJson(201, doc);
}

void Access::deleteKey() {
  if (!admin(true)) return;
  StaticJsonDocument<128> input;
  if (!jsonBody(input)) return;
  const char* id = input["id"] | "";
  Store& candidate = scratch_;
  candidate = store_;
  for (auto& key : candidate.keys) {
    if (!key.id || idText(key.id) != id) continue;
    key = {};
    if (!persist(candidate)) { error(503, "storage_locked"); return; }
    ++generation_;
    StaticJsonDocument<64> doc;
    doc["ok"] = true;
    sendJson(200, doc);
    return;
  }
  error(404, "key_not_found");
}
} // namespace riden
