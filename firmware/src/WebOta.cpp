#include "WebOta.h"
#include "OtaService.h"
#include "OtaTrailer.h"
#include "riden_build.h"

#include <Updater.h>
#include <algorithm>
#include <ctype.h>
#include <memory>

#define OTA_STRING_IMPL(x) #x
#define OTA_STRING(x) OTA_STRING_IMPL(x)
#ifdef RIDEN_WRITE_SETPOINTS
#define OTA_WRITE_SETPOINTS "1"
#else
#define OTA_WRITE_SETPOINTS "0"
#endif
#ifdef RIDEN_WRITE_OUTPUT
#define OTA_WRITE_OUTPUT "1"
#else
#define OTA_WRITE_OUTPUT "0"
#endif

namespace riden {
namespace {
constexpr char target[] = OTA_STRING(RIDEN_SIM) "," OTA_STRING(RIDEN_BENCH) ","
    OTA_STRING(RIDEN_BAUD) "," OTA_STRING(RIDEN_UNIT) "," OTA_STRING(RIDEN_FIXTURE) ","
    OTA_WRITE_SETPOINTS "," OTA_WRITE_OUTPUT;
constexpr char path[] = "/api/v1/ota";
constexpr uint32_t uploadTimeoutMs = 90000;
constexpr uint32_t idleTimeoutMs = 5000;
WebOtaAuthorize authorizeRequest = nullptr;
bool (*safeToUpdate)() = nullptr;
bool rebootPending = false;
uint32_t rebootAt = 0;

size_t maxSize() {
    // Update.end(false) always aborts while remaining() is nonzero.
    // Leave at least one byte beyond the largest permitted uploaded image.
    const size_t free = ESP.getFreeSketchSpace();
    return free > 4 ? (free - 1) & ~size_t(3) : 0;
}

void reply(WiFiClient& client, const char* status, const String& body) {
    client.print(F("HTTP/1.1 "));
    client.print(status);
    client.print(F("\r\nContent-Type: application/json\r\nCache-Control: no-store\r\n"
                   "Connection: close\r\nContent-Length: "));
    client.print(body.length());
    client.print(F("\r\n\r\n"));
    client.print(body);
    client.flush(1000);
}
void error(WiFiClient& client, const char* status, const char* code) {
    reply(client, status, String(F("{\"error\":\"")) + code + F("\"}"));
}

class Reader {
public:
    explicit Reader(WiFiClient& client) : client_(client), start_(millis()) {}
    bool read(uint8_t* data, size_t count) {
        uint32_t last = millis();
        while (count != 0 && uint32_t(millis() - start_) < uploadTimeoutMs &&
               uint32_t(millis() - last) < idleTimeoutMs) {
            const int available = client_.available();
            if (available > 0) {
                const int got = client_.read(data, std::min(count, size_t(available)));
                if (got > 0) {
                    count -= got;
                    data += got;
                    consumed += got;
                    last = millis();
                }
            } else if (!client_.connected()) {
                return false;
            }
            yield();
        }
        return count == 0;
    }
    bool line(String& value) {
        value = "";
        uint8_t byte = 0;
        while (value.length() < 1024 && read(&byte, 1)) {
            if (byte == '\r') {
                return read(&byte, 1) && byte == '\n';
            }
            if (byte < 32 || byte > 126 || !value.concat(char(byte))) return false;
        }
        return false;
    }
    size_t consumed = 0;
private:
    WiFiClient& client_;
    const uint32_t start_;
};

struct Headers {
    String cookie, origin, host, csrf, authorization, type, length;
    bool read(Reader& reader) {
        String line;
        for (unsigned count = 0; count < 48 && reader.consumed < 8192; ++count) {
            if (!reader.line(line)) return false;
            if (line.isEmpty()) return true;
            const int colon = line.indexOf(':');
            if (colon < 1) return false;
            String name = line.substring(0, colon);
            for (unsigned i = 0; i < name.length(); ++i) {
                const char c = name[i];
                if (!isalnum(static_cast<unsigned char>(c)) &&
                    !strchr("!#$%&'*+-.^_`|~", c)) return false;
            }
            String value = line.substring(colon + 1);
            value.trim();
            name.toLowerCase();
            String* slot = nullptr;
            if (name == "cookie") slot = &cookie;
            else if (name == "origin") slot = &origin;
            else if (name == "host") slot = &host;
            else if (name == "x-csrf-token") slot = &csrf;
            else if (name == "authorization") slot = &authorization;
            else if (name == "content-type") slot = &type;
            else if (name == "content-length") slot = &length;
            else if (name == "transfer-encoding" || name == "expect") return false;
            if (slot) {
                if (!slot->isEmpty() || value.isEmpty()) return false;
                *slot = value;
            }
        }
        return false;
    }
};

bool parseLength(const String& text, size_t limit, size_t& value) {
    value = 0;
    if (text.isEmpty()) return false;
    for (unsigned i = 0; i < text.length(); ++i) {
        const char c = text[i];
        if (c < '0' || c > '9' || value > limit / 10) return false;
        value = value * 10 + c - '0';
        if (value > limit) return false;
    }
    return value != 0;
}

// A browser FormData upload has one file and no additional fields.
bool multipartStart(Reader& reader, const String& type, String& suffix) {
    constexpr char prefix[] = "multipart/form-data; boundary=";
    if (!type.startsWith(prefix)) return false;
    String boundary = type.substring(sizeof(prefix) - 1);
    if (boundary.startsWith("\"") && boundary.endsWith("\""))
        boundary = boundary.substring(1, boundary.length() - 1);
    if (boundary.length() < 1 || boundary.length() > 70) return false;
    for (unsigned i = 0; i < boundary.length(); ++i) {
        const char c = boundary[i];
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')) return false;
    }
    String line;
    if (!reader.line(line) || line != String("--") + boundary) return false;
    if (!reader.line(line) ||
        !line.startsWith("Content-Disposition: form-data; name=\"firmware\"; filename=\"") ||
        !line.endsWith("\"")) return false;
    if (!reader.line(line) || !line.startsWith("Content-Type: ") ||
        !reader.line(line) || !line.isEmpty()) return false;
    suffix = String("\r\n--") + boundary + "--\r\n";
    return true;
}

// Reject an interior MIME delimiter, including one split between flash chunks.
class BoundaryCheck {
public:
    explicit BoundaryCheck(const String& suffix)
        : prefix_(suffix.substring(0, suffix.length() - 4)) {}
    bool clean(const uint8_t* data, size_t count) {
        while (count--) {
            const char c = *data++;
            if (c == prefix_[matched_]) {
                if (++matched_ == prefix_.length()) return false;
            } else {
                matched_ = c == '\r' ? 1 : 0;
            }
        }
        return true;
    }
private:
    const String prefix_;
    size_t matched_ = 0;
};

class PendingUpdate {
public:
    ~PendingUpdate() {
        if (active && Update.isRunning()) Update.end(false);
    }
    bool begin() {
        active = Update.begin(ESP.getFreeSketchSpace(), U_FLASH);
        return active;
    }
    bool finish() {
        const bool ok = Update.end(true);
        active = false;
        return ok;
    }
private:
    bool active = false;
};

void upload(WiFiClient& client) {
    Reader reader(client);
    Headers headers;
    if (!headers.read(reader)) { error(client, "400 Bad Request", "invalid_headers"); return; }
    if (!authorizeRequest || !authorizeRequest(headers.cookie, headers.origin, headers.host,
                                               headers.csrf, headers.authorization)) {
        error(client, "403 Forbidden", "admin_required"); return;
    }
    if (rebootPending || !otaReady() || otaSignatureLength() == 0 || otaBusy() || Update.isRunning()) {
        error(client, "409 Conflict", "ota_unavailable"); return;
    }
    if (!safeToUpdate || !safeToUpdate()) {
        error(client, "409 Conflict", "output_not_verified_off"); return;
    }

    size_t contentLength = 0;
    const size_t limit = maxSize();
    if (!parseLength(headers.length, limit + 2048, contentLength)) {
        error(client, "413 Payload Too Large", "invalid_size"); return;
    }
    const size_t start = reader.consumed;
    String suffix;
    if (!multipartStart(reader, headers.type, suffix)) {
        error(client, "400 Bad Request", "invalid_multipart"); return;
    }
    const size_t overhead = reader.consumed - start + suffix.length();
    const size_t tailSize = OtaTrailerSize + otaSignatureLength() + sizeof(uint32_t);
    if (contentLength < overhead + tailSize + 4 || contentLength - overhead > limit ||
        (contentLength - overhead) % 4 != 0) {
        error(client, "413 Payload Too Large", "invalid_size"); return;
    }
    const size_t imageSize = contentLength - overhead;
    // Leave the entire signed trailer and signature in RAM until verified.
    // This also bounds reads independently of the HTTP client's framing.
    std::unique_ptr<uint8_t[]> tail(new (std::nothrow) uint8_t[tailSize]);
    if (!tail) { error(client, "503 Service Unavailable", "low_memory"); return; }
    PendingUpdate pending;
    if (!pending.begin()) { error(client, "503 Service Unavailable", "update_begin_failed"); return; }

    BoundaryCheck delimiter(suffix);
    uint8_t buffer[512];
    size_t remaining = imageSize - tailSize;
    bool first = true;
    while (remaining) {
        const size_t count = std::min(remaining, sizeof(buffer));
        if (!reader.read(buffer, count)) { error(client, "400 Bad Request", "upload_interrupted"); return; }
        if (first && buffer[0] != 0xe9) { error(client, "400 Bad Request", "invalid_image"); return; }
        first = false;
        if (!delimiter.clean(buffer, count)) { error(client, "400 Bad Request", "invalid_multipart"); return; }
        if (Update.write(buffer, count) != count) { error(client, "500 Internal Server Error", "flash_write_failed"); return; }
        remaining -= count;
    }
    if (!reader.read(tail.get(), tailSize) || !reader.read(buffer, suffix.length()) ||
        memcmp(buffer, suffix.c_str(), suffix.length()) != 0 ||
        reader.consumed - start != contentLength || !client.connected()) {
        error(client, "400 Bad Request", "upload_interrupted"); return;
    }

    if (!delimiter.clean(tail.get(), tailSize)) {
        error(client, "400 Bad Request", "invalid_multipart"); return;
    }
    const uint8_t* sig = tail.get() + tailSize - 4;
    const uint32_t sigLength = uint32_t(sig[0]) | uint32_t(sig[1]) << 8 |
        uint32_t(sig[2]) << 16 | uint32_t(sig[3]) << 24;
    if (sigLength != otaSignatureLength() || !compatibleOtaTrailer(tail.get(), target)) {
        error(client, "400 Bad Request", "incompatible_image"); return;
    }
    if (Update.write(tail.get(), tailSize) != tailSize) {
        error(client, "500 Internal Server Error", "flash_write_failed"); return;
    }
    if (!authorizeRequest(headers.cookie, headers.origin, headers.host,
                          headers.csrf, headers.authorization)) {
        error(client, "403 Forbidden", "admin_required"); return;
    }
    if (!safeToUpdate() || !client.connected()) {
        error(client, "409 Conflict", "output_not_verified_off"); return;
    }
    // The global updater is configured with the persistent BearSSL verifier
    // by otaBegin. No boot command is written until end verifies the signature.
    if (!pending.finish()) {
        error(client, "400 Bad Request", "signature_or_image_invalid"); return;
    }
    rebootPending = true;
    otaScheduleReboot();
    rebootAt = millis() + 500;
    reply(client, "200 OK", F("{\"ok\":true,\"rebooting\":true}"));
}
} // namespace

void webOtaBegin(ESP8266WebServer& server, WebOtaAuthorize authorize, bool (*safe)()) {
    authorizeRequest = authorize;
    safeToUpdate = safe;
    otaSetSafety(safe);
    server.on(path, HTTP_GET, [&server]() {
        server.sendHeader("Cache-Control", "no-store");
        server.send(200, "application/json", String(F("{\"ready\":")) +
            (otaReady() ? "true" : "false") + F(",\"busy\":") +
            ((otaBusy() || rebootPending) ? "true" : "false") +
            F(",\"max_size\":") + maxSize() + "}");
    });
    server.addHook([](const String& method, const String& uri, WiFiClient* client,
                      ESP8266WebServer::ContentTypeFunction) {
        if (method != "POST" || uri != path) return ESP8266WebServer::CLIENT_REQUEST_CAN_CONTINUE;
        upload(*client);
        return ESP8266WebServer::CLIENT_MUST_STOP;
    });
}

void webOtaHandle() {
    if (rebootPending && int32_t(millis() - rebootAt) >= 0) ESP.restart();
}
} // namespace riden
