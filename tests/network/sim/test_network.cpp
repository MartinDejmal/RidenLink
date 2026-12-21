#include "Fake.h"

uint32_t nowMs = 0;
FakeESP ESP;
FakeEEPROM EEPROM;
FakeWiFi WiFi;

#include "../../../firmware/src/Network.cpp"

static void reboot() {
    // Reset volatile firmware and radio state while retaining filesystem and EEPROM.
    active = {};
    candidate = {};
    setupServer.reset();
    storageReady = configured = setupActive = freshVolume = false;
    testing = queued = rebooting = settling = false;
    lastRetry = started = connectedSince = queuedAt = 0;
    state = "setup";
    memset(csrf, 0, sizeof(csrf));
    WiFi = FakeWiFi();
    ESP.restarted = false;
    nowMs = 0;
    networkBegin();
}
static void advance(uint32_t duration) {
    nowMs += duration;
    networkHandle();
}
static void legacy() {
    LegacyNetwork old{};
    old.magic = 0x524c4e31;
    strcpy(old.ssid, "fixture-legacy");
    strcpy(old.password, "legacy-password");
    old.checksum = riden::networkChecksum(&old, offsetof(LegacyNetwork, checksum));
    const auto* bytes = reinterpret_cast<const uint8_t*>(&old);
    EEPROM.bytes.assign(bytes, bytes + sizeof(old));
}
static riden::NetworkConfig stored() {
    riden::NetworkConfig value{};
    assert(readNetwork(Current, value));
    return value;
}
static void migration() {
    legacy();
    const auto bytes = EEPROM.bytes;
    networkBegin();
    assert(String(networkSsid()) == "fixture-legacy");
    assert(WiFi.ssid == "fixture-legacy" && WiFi.password == "legacy-password");
    assert(networkFS.formats == 1 && EEPROM.bytes == bytes);
    assert(String(stored().ssid) == "fixture-legacy");
    const unsigned reads = EEPROM.reads;
    reboot();
    assert(EEPROM.reads == reads && networkFS.formats == 1);
    assert(!networkSetupActive() && WiFi.currentMode == WIFI_STA);
}
static void change() {
    migration();
    assert(networkChange("fixture-new", "new-password", "fixture-new-device"));
    assert(networkTestActive() && String(networkState()) == "testing");
    assert(!networkChange("fixture-other", "other-password", "fixture-other"));
    advance(ResponseGraceMs-1);
    assert(networkChangeQueued() && networkTestActive() && WiFi.ssid == "fixture-legacy");
    // Account for time consumed in the HTTP response, then allow its ACK to drain.
    networkResponseSent();
    advance(ResponseGraceMs-1);
    assert(networkChangeQueued() && WiFi.ssid == "fixture-legacy");
    advance(1);
    assert(!networkChangeQueued() && networkTestActive());
    assert(WiFi.ssid == "fixture-new" && String(stored().ssid) == "fixture-legacy");
    WiFi.connect();
    advance(100);
    advance(2999);
    assert(String(stored().ssid) == "fixture-legacy");
    advance(1);
    assert(String(stored().ssid) == "fixture-new" && networkTestActive());
    advance(699);
    assert(!ESP.restarted);
    advance(1);
    assert(ESP.restarted);
    reboot();
    assert(String(networkHostname()) == "fixture-new-device");
    assert(String(networkSsid()) == "fixture-new");
    assert(WiFi.password == "new-password" && !networkTestActive());
}
static void timeout() {
    migration();
    assert(networkChange("fixture-invalid", "bad-password", "fixture-invalid"));
    advance(ResponseGraceMs);
    advance(34999);
    assert(networkTestActive() && String(stored().ssid) == "fixture-legacy");
    advance(1);
    assert(String(networkState()) == "reverted" && !networkTestActive());
    assert(WiFi.ssid == "fixture-legacy");
    assert(String(stored().ssid) == "fixture-legacy" && !ESP.restarted);
    reboot();
    assert(WiFi.ssid == "fixture-legacy");
}
static void setup() {
    networkBegin();
    assert(networkSetupActive() && WiFi.APenabled);
    assert(WiFi.currentMode == WIFI_AP_STA && WiFi.acceptsAP("fixture-setup-password"));
    assert(!WiFi.acceptsAP("wrong-setup-password"));
    assert(setupServer->request(HTTP_GET, WiFi.ip) == 403);
    assert(setupServer->request(HTTP_GET, WiFi.setupIP) == 200);
    assert(setupServer->response.find("fixture&amp;network") != String::npos);
    const std::map<String, String> wrongToken{
        {"token", "incorrect"}, {"ssid", "fixture-new"}, {"password", "new-password"}, {"hostname", "fixture-new"}
    };
    assert(setupServer->request(HTTP_POST, WiFi.setupIP, wrongToken) == 403);
    auto values = wrongToken;
    values["token"] = csrf;
    assert(setupServer->request(HTTP_POST, WiFi.ip, values) == 403);
    assert(!networkTestActive());
    assert(setupServer->request(HTTP_POST, WiFi.setupIP, values) == 202);
    assert(setupServer->connection.flushed == 1);
    advance(ResponseGraceMs-1);
    assert(networkChangeQueued() && WiFi.connections == 0 && WiFi.APenabled);
    assert(setupServer->request(HTTP_POST, WiFi.setupIP, values) == 400);
    advance(1);
    assert(networkTestActive() && WiFi.APenabled && WiFi.currentMode == WIFI_AP_STA);
    advance(35000);
    assert(String(networkState()) == "reverted" && WiFi.APenabled && !networkTestActive());
    assert(!networkFS.exists(Current));
    assert(setupServer->request(HTTP_POST, WiFi.setupIP, values) == 202);
    advance(ResponseGraceMs);
    WiFi.connect();
    networkHandle();
    advance(3000);
    advance(700);
    assert(ESP.restarted && String(stored().ssid) == "fixture-new");
    reboot();
    assert(!networkSetupActive() && !WiFi.APenabled && WiFi.currentMode == WIFI_STA);
}
static void outage() {
    migration();
    WiFi.disconnect(false);
    advance(30001);
    assert(WiFi.reconnects == 1 && !networkSetupActive() && !WiFi.APenabled);
    advance(30001);
    assert(WiFi.reconnects == 2 && !networkSetupActive());
}
static void damaged() {
    legacy();
    networkFS.mounted = false;
    ESP.erased = false;
    networkBegin();
    assert(String(networkState()) == "storage_error");
    assert(networkFS.formats == 0 && !networkSetupActive() && WiFi.currentMode == WIFI_OFF);
    assert(!networkChange("fixture", "fixture-password", "fixture-device"));
}
static void corruptRecord() {
    migration();
    networkFS.files[Current][0] ^= 0x01;
    const auto bytes = networkFS.files[Current];
    reboot();
    assert(String(networkState()) == "storage_error" && !networkSetupActive());
    assert(networkFS.files[Current] == bytes && WiFi.currentMode == WIFI_OFF);
}
static void failedSave() {
    migration();
    networkFS.failRename = true;
    assert(networkChange("fixture-new", "new-password", "fixture-new"));
    advance(ResponseGraceMs);
    WiFi.connect();
    networkHandle();
    advance(3000);
    assert(String(networkState()) == "storage_error" && String(stored().ssid) == "fixture-legacy");
    assert(!ESP.restarted && !networkTestActive() && WiFi.ssid == "fixture-legacy");
    reboot();
    assert(WiFi.ssid == "fixture-legacy");
}
static void clockStore() {
    migration();
    String host, zone;
    const auto network = networkFS.files[Current];
    assert(!loadClockConfig(host,zone));
    assert(storeClockConfig("pool.ntp.org","Europe/Prague"));
    reboot();
    assert(loadClockConfig(host,zone) && host=="pool.ntp.org" && zone=="Europe/Prague");
    networkFS.failRename=true;
    assert(!storeClockConfig("","UTC"));
    assert(loadClockConfig(host,zone) && host=="pool.ntp.org");
    networkFS.files["/clock"][0]^=1;
    assert(!loadClockConfig(host,zone));
    assert(networkFS.files[Current]==network);
}
static void protocolsStore() {
    using namespace riden;
    migration();
    const auto network = networkFS.files[Current];
    bool scpi = true, modbus = true;
    assert(loadLabConfig(scpi, modbus) && !scpi && !modbus);
    for (unsigned flags = 0; flags < 4; ++flags) {
        assert(storeLabConfig(flags & 1, flags & 2));
        reboot();
        assert(loadLabConfig(scpi, modbus));
        assert(scpi == bool(flags & 1) && modbus == bool(flags & 2));
    }

    // Interrupted disable must never revive the older enabled configuration.
    networkFS.files[LabConfigTemp] = {1};
    reboot();
    assert(!loadLabConfig(scpi, modbus) && !scpi && !modbus);
    assert(storeLabConfig(true, true));
    networkFS.failRename = true;
    assert(!storeLabConfig(false, false));
    reboot();
    assert(!loadLabConfig(scpi, modbus) && !scpi && !modbus);
    networkFS.failRename = false;
    assert(storeLabConfig(true, true));

    // Invalid checksum and unavailable storage fail closed.
    networkFS.files[LabConfigCurrent][0] ^= 1;
    reboot();
    assert(!loadLabConfig(scpi, modbus) && !scpi && !modbus);
    assert(storeLabConfig(false, true));
    assert(loadLabConfig(scpi, modbus) && !scpi && modbus);
    assert(networkFS.files[Current] == network);
    storageReady = false;
    assert(!storeLabConfig(true, true));
    assert(!loadLabConfig(scpi, modbus) && !scpi && !modbus);
    // Erasing the network volume erases the optional protocol configuration.
    networkFS.files.clear();
    storageReady = true;
    assert(loadLabConfig(scpi, modbus) && !scpi && !modbus);
}
int main(int argc, char** argv) {
    assert(argc == 2);
    const String scenario = argv[1];
    if (scenario == "migration") migration();
    else if (scenario == "change") change();
    else if (scenario == "timeout") timeout();
    else if (scenario == "setup") setup();
    else if (scenario == "outage") outage();
    else if (scenario == "damaged") damaged();
    else if (scenario == "corrupt") corruptRecord();
    else if (scenario == "failed-save") failedSave();
    else if (scenario == "clock") clockStore();
    else if (scenario == "protocols") protocolsStore();
    else return 1;
}
