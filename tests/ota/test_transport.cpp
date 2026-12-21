#include "ESP8266WebServer.h"
#include "Updater.h"
#include "OtaTrailer.h"
#include <cassert>
#include <cstring>

uint32_t clockMs = 0;
FakeESP ESP;
FakeUpdate Update;
static bool rebootScheduled = false;
static bool ready = true;
namespace riden {
bool otaBusy() { return rebootScheduled; }
bool otaReady() { return ready; }
size_t otaSignatureLength() { return 256; }
void otaSetSafety(bool (*)()) {}
void otaScheduleReboot() { rebootScheduled = true; }
}

#include "../../firmware/src/WebOta.cpp"

static unsigned safeCalls = 0, authCalls = 0;
static bool allowFinalSafety = true, allowFinalAuth = true;
bool safety() { return ++safeCalls == 1 || allowFinalSafety; }
bool auth(const String& cookie, const String& origin, const String& host,
          const String& csrf, const String& authorization) {
    ++authCalls;
    return cookie == "session=valid" && origin == "http://device" && host == "device" &&
        csrf == "valid" && authorization.empty() && (authCalls == 1 || allowFinalAuth);
}

std::string firmware(const char* target = "0,0,115200,1,0,0,0") {
    std::string file(512, 'x');
    file[0] = char(0xe9);
    std::string trailer("RIDENLINK-OTA1", 15);
    trailer += target;
    trailer += '\0';
    trailer += "0.8.0";
    trailer.resize(riden::OtaTrailerSize, '\0');
    file += trailer;
    file.append(256, 's');
    file.append("\0\1\0\0", 4);
    return file;
}
std::string body(const std::string& file) {
    return "--abc-123\r\nContent-Disposition: form-data; name=\"firmware\"; filename=\"signed.bin\"\r\n"
           "Content-Type: application/octet-stream\r\n\r\n" + file + "\r\n--abc-123--\r\n";
}
std::string request(const std::string& payload, int lengthAdjust = 0,
                    const std::string& headers = "") {
    return "Host: device\r\nOrigin: http://device\r\nCookie: session=valid\r\nX-CSRF-Token: valid\r\n"
           "Content-Type: multipart/form-data; boundary=abc-123\r\nContent-Length: " +
           std::to_string(int(payload.size()) + lengthAdjust) + "\r\n" + headers + "\r\n" + payload;
}
void reset() {
    clockMs = 0;
    safeCalls = authCalls = 0;
    allowFinalSafety = allowFinalAuth = true;
    rebootScheduled = false;
    ready = true;
    ESP = {};
    Update = {};
}
void failure(ESP8266WebServer& server, const std::string& input, const char* reason) {
    WiFiClient client(input);
    assert(server.hook("POST", "/api/v1/ota", &client, nullptr) ==
           ESP8266WebServer::CLIENT_MUST_STOP);
    assert(client.output.find(reason) != std::string::npos);
    assert(!Update.isRunning() && Update.finalized == 0 && !rebootScheduled);
}
int main() {
    ESP8266WebServer server;
    riden::webOtaBegin(server, auth, safety);
    reset();
    failure(server, request(body(firmware()), 0, "Cookie: another\r\n"), "invalid_headers");
    reset();
    failure(server, request(body(firmware()), 0, "Authorization: Bearer read\r\n"), "admin_required");
    assert(Update.began == 0);
    reset();
    failure(server, request(body(firmware()), 0, "Transfer-Encoding: chunked\r\n"), "invalid_headers");
    reset();
    failure(server, request(body(firmware()), 1), "invalid_size");
    reset();
    failure(server, request(body(firmware()), -4), "upload_interrupted");
    assert(Update.aborted == 1);
    reset();
    auto invalidBody = body(firmware());
    invalidBody.pop_back();
    failure(server, request(invalidBody, 1), "upload_interrupted");
    assert(Update.aborted == 1);
    reset();
    auto wrongBoundary = body(firmware());
    wrongBoundary[2] = 'z';
    failure(server, request(wrongBoundary), "invalid_multipart");
    assert(Update.began == 0);
    reset();
    failure(server, request(body(firmware("0,0,115200,1,0,1,0"))), "incompatible_image");
    assert(Update.aborted == 1);
    reset();
    auto withDelimiter = firmware();
    withDelimiter.replace(507, 11, "\r\n--abc-123");
    failure(server, request(body(withDelimiter)), "invalid_multipart");
    assert(Update.aborted == 1);
    reset();
    allowFinalSafety = false;
    failure(server, request(body(firmware())), "output_not_verified_off");
    assert(Update.aborted == 1 && safeCalls == 2);
    reset();
    allowFinalAuth = false;
    failure(server, request(body(firmware())), "admin_required");
    assert(Update.aborted == 1 && authCalls == 2);
    reset();
    Update.signatureValid = false;
    WiFiClient badSignature(request(body(firmware())));
    server.hook("POST", "/api/v1/ota", &badSignature, nullptr);
    assert(badSignature.output.find("signature_or_image_invalid") != std::string::npos);
    assert(Update.finalized == 1 && !Update.isRunning() && !rebootScheduled);
    reset();
    WiFiClient valid(request(body(firmware())));
    assert(server.hook("POST", "/api/v1/ota", &valid, nullptr) ==
           ESP8266WebServer::CLIENT_MUST_STOP);
    assert(valid.output.find("200 OK") != std::string::npos);
    assert(Update.finalized == 1 && rebootScheduled && safeCalls == 2 && authCalls == 2);
    const auto signedImage = firmware();
    assert(Update.bytes == std::vector<uint8_t>(signedImage.begin(), signedImage.end()));
    assert(!ESP.restarted);
    clockMs += 500;
    riden::webOtaHandle();
    assert(ESP.restarted);
    reset();
    riden::rebootPending = false;
    auto privateImage = firmware();
    privateImage.replace(512, 15, std::string("RIDENLINK-PRV1", 15));
    WiFiClient privateUpload(request(body(privateImage)));
    server.hook("POST", "/api/v1/ota", &privateUpload, nullptr);
    assert(privateUpload.output.find("200 OK") != std::string::npos);
    assert(Update.finalized == 1 && rebootScheduled);
}
