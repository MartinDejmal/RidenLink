#include "OtaService.h"
#include "riden_config.h"

#include <ArduinoOTA.h>
#include <ESP8266mDNS.h>
#include "riden_build.h"
#include <BearSSLHelpers.h>
#include <ESP8266WiFi.h>
#include <Updater.h>

namespace riden {
namespace {

bool configured = false;
bool listening = false;
bool busy = false;
bool pendingReboot = false;
size_t signatureLength = 0;
bool (*safeToUpdate)() = nullptr;
bool disconnected = false;
IPAddress listenerAddress;
WiFiEventHandler disconnectHandler;

}  // namespace

void otaBegin(const char* hostname) {
    if (configured || hostname == nullptr || *hostname == '\0' ||
        RIDEN_OTA_PASSWORD[0] == '\0') {
        return;
    }

    // Updater stores these pointers for every subsequent update, so all three
    // instances must survive for the lifetime of the running firmware.
    static BearSSL::PublicKey publicKey(RIDEN_PUBLIC_KEY_PEM);
    if (!publicKey.isRSA() || publicKey.getRSA()->nlen < 256) {
        return;
    }
    static BearSSL::HashSHA256 hash;
    static BearSSL::SigningVerifier verifier(&publicKey);
    Update.installSignature(&hash, &verifier);
    signatureLength = verifier.length();

    ArduinoOTA.setHostname(hostname);
    ArduinoOTA.setPort(8266);
    ArduinoOTA.setPassword(RIDEN_OTA_PASSWORD);
    ArduinoOTA.setRebootOnSuccess(true);
    ArduinoOTA.onStart([]() {
        busy = true;
        if (ArduinoOTA.getCommand() != U_FLASH || (safeToUpdate && !safeToUpdate())) {
            // Core 3.1.2 has no abort(). ArduinoOTA invokes this callback
            // after Update.begin but before it receives any image bytes.
            // Ending an empty update fails and clears it without a flash write.
            Update.end();
        }
    });
    // The core may report a connection error before returning from handle().
    // Keep busy set until handle returns, including during signature verification.
    disconnectHandler = WiFi.onStationModeDisconnected(
        [](const WiFiEventStationModeDisconnected&) { disconnected = true; });
    configured = true;
}

void otaHandle() {
    if (!configured || pendingReboot) {
        return;
    }

    const IPAddress address = WiFi.localIP();
    const bool connected = WiFi.status() == WL_CONNECTED && address.isSet();

    // Do this in the main loop, not from an SDK Wi-Fi event callback. A brief
    // disconnect/reconnect can retain the same IP between successive loops.
    if (listening && (disconnected || !connected || address != listenerAddress)) {
        ArduinoOTA.end();
        listening = false;
    }
    disconnected = false;
    if (!connected) {
        return;
    }

    if (!listening) {
        ArduinoOTA.begin();
        // ArduinoOTA owns begin/update/end, including rebinds after DHCP changes.
        if (MDNS.isRunning()) {
            MDNS.addService("http", "tcp", 80);
            MDNS.addService("ridenlink", "tcp", 80);
            MDNS.addServiceTxt("ridenlink", "tcp", "api", "1");
            MDNS.addServiceTxt("ridenlink", "tcp", "model", "RD6006");
            MDNS.addServiceTxt("ridenlink", "tcp", "version", RIDEN_VERSION);
        }
        listenerAddress = address;
        listening = true;
    }

    ArduinoOTA.handle();
    busy = false;
}

bool otaBusy() {
    return busy || pendingReboot;
}

void otaSetSafety(bool (*safe)()) { safeToUpdate = safe; }
size_t otaSignatureLength() { return signatureLength; }
void otaScheduleReboot() { pendingReboot = true; }

bool otaReady() {
    return listening && !disconnected && WiFi.status() == WL_CONNECTED &&
           WiFi.localIP() == listenerAddress;
}

}  // namespace riden
