#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <LittleFS.h>
#include <flash_hal.h>
#include <memory>
#include "Network.h"
#include "NetworkConfig.h"
#include "LabConfigStorage.h"
#include "riden_build.h"
#include "riden_config.h"

#ifndef RIDEN_HOSTNAME
#define RIDEN_HOSTNAME "ridenlink"
#endif
#ifndef RIDEN_WIFI_SSID
#define RIDEN_WIFI_SSID ""
#endif
#ifndef RIDEN_WIFI_PASSWORD
#define RIDEN_WIFI_PASSWORD ""
#endif
#ifndef RIDEN_SETUP_PASSWORD
#define RIDEN_SETUP_PASSWORD ""
#endif

namespace {
using namespace riden;
struct LegacyNetwork {
  uint32_t magic;
  char ssid[33];
  char password[64];
  uint32_t checksum;
};
// Access owns [512,576) KiB of the filesystem partition. The dedicated
// network volume never formats or writes the legacy EEPROM or Access volume.
constexpr uint32_t VolumeOffset = 576 * 1024, VolumeSize = 64 * 1024;
const uint32_t volumeAddress = FS_PHYS_ADDR + VolumeOffset;
FS networkFS(FSImplPtr(new littlefs_impl::LittleFSImpl(
    volumeAddress, VolumeSize, FS_PHYS_PAGE, FS_PHYS_BLOCK, 3)));
constexpr char Current[] = "/network", Temp[] = "/network-tmp";
NetworkConfig active{}, candidate{};
std::unique_ptr<ESP8266WebServer> setupServer;
bool storageReady = false, configured = false, setupActive = false, freshVolume = false;
bool testing = false, queued = false, rebooting = false;
constexpr uint32_t ResponseGraceMs = 1000;
uint32_t lastRetry = 0, started = 0, connectedSince = 0, queuedAt = 0;
bool settling = false;
const char* state = "setup";
char csrf[33]{};

bool erasedVolume() {
  uint32_t block[128];
  for (uint32_t offset = 0; offset < VolumeSize; offset += sizeof(block)) {
    if (!ESP.flashRead(volumeAddress + offset, block, sizeof(block))) return false;
    for (uint32_t value : block) if (value != UINT32_MAX) return false;
    yield();
  }
  return true;
}
bool mountVolume() {
  if (FS_PHYS_SIZE < VolumeOffset + VolumeSize) return false;
  networkFS.setConfig(LittleFSConfig(false));
  if (networkFS.begin()) return true;
  freshVolume = erasedVolume();
  return freshVolume && networkFS.format() && networkFS.begin();
}
bool readNetwork(const char* path, NetworkConfig& value) {
  File file = networkFS.open(path, "r");
  return file && file.size() == sizeof(value) &&
      file.read(reinterpret_cast<uint8_t*>(&value), sizeof(value)) == sizeof(value) && validNetwork(value);
}
bool saveNetwork(const NetworkConfig& value) {
  if (!storageReady) return false;
  File temp = networkFS.open(Temp, "w");
  if (!temp) return false;
  const bool written = temp.write(reinterpret_cast<const uint8_t*>(&value), sizeof(value)) == sizeof(value);
  temp.close();
  NetworkConfig verified{};
  if (!written || !readNetwork(Temp, verified) || verified.checksum != value.checksum) return false;
  // LittleFS rename atomically replaces the old file; a reset before this step
  // always leaves the previously committed configuration on disk.
  return networkFS.rename(Temp, Current) && readNetwork(Current, verified) && verified.checksum == value.checksum;
}
bool loadLegacy(NetworkConfig& result) {
  LegacyNetwork old{};
  EEPROM.begin(sizeof(old));
  EEPROM.get(0, old);
  EEPROM.end();
  return old.magic == 0x524c4e31 && !old.ssid[32] && !old.password[63] &&
      old.checksum == networkChecksum(&old, offsetof(LegacyNetwork, checksum)) &&
      strlen(old.password) >= 8 && makeNetwork(result, old.ssid, old.password, RIDEN_HOSTNAME);
}
void connectTo(const NetworkConfig& value, bool keepAP = false) {
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false);
  WiFi.mode(keepAP ? WIFI_AP_STA : WIFI_STA);
  WiFi.hostname(value.hostname);
  WiFi.begin(value.ssid, value.password);
  WiFi.setAutoReconnect(true);
  lastRetry = millis();
}
void failCandidate(const char* failure) {
  testing = settling = false;
  candidate = {};
  state = failure;
  if (configured) connectTo(active);
  else {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);
    if (setupActive) { WiFi.mode(WIFI_AP_STA); WiFi.scanNetworks(true); }
  }
}
void setupResponse(int status, const String& body) {
  setupServer->sendHeader("Cache-Control", "no-store");
  setupServer->sendHeader("X-Frame-Options", "DENY");
  setupServer->sendHeader("Content-Security-Policy", "default-src 'none'; form-action 'self'; frame-ancestors 'none'");
  setupServer->send(status, "text/html; charset=utf-8", body);
}
bool fromAP() { return setupServer->client().localIP() == WiFi.softAPIP(); }
String escapeHtml(const String& text) {
  String result;
  for (size_t i = 0; i < text.length(); ++i) {
    switch (text[i]) {
      case '&': result += F("&amp;"); break;
      case '<': result += F("&lt;"); break;
      case '>': result += F("&gt;"); break;
      case '"': result += F("&quot;"); break;
      default: result += text[i];
    }
  }
  return result;
}
void setupPage() {
  if (!fromAP()) { setupResponse(403, F("Forbidden")); return; }
  String body = F("<!doctype html><html lang=cs><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
                  "<title>RIDEN Link · Připojení</title><h1>RIDEN Link</h1><h2>Nastavení Wi-Fi</h2>"
                  "<p>Vyberte síť 2,4 GHz nebo zadejte její název. Po úspěšném připojení se modul restartuje. Adresu zjistíte v routeru.</p><p>Stav · ");
  body += state;
  body += F("</p><form method=post action=/><input type=hidden name=token value=\"");
  body += csrf;
  body += F("\"><p><label>Wi-Fi (SSID) <input name=ssid required maxlength=32 list=networks></label></p><datalist id=networks>");
  const int count = WiFi.scanComplete();
  for (int i = 0; i < count && i < 20; ++i) {
    body += F("<option value=\""); body += escapeHtml(WiFi.SSID(i)); body += F("\">");
  }
  body += F("</datalist><p><label>Heslo sítě <input type=password name=password minlength=8 maxlength=63 required></label></p><p><label>Název zařízení <input name=hostname required maxlength=32 value=\"");
  body += escapeHtml(networkHostname());
  body += F("\"></label></p><button>Připojit</button></form><p><a href=/>Obnovit stav a seznam sítí</a></p>");
  setupResponse(200, body);
}
void startSetup() {
  const char* password = RIDEN_SETUP_PASSWORD;
  if (!password || strlen(password) < 12 || strlen(password) > 63) { state = "setup_unavailable"; return; }
  char ssid[32];
  snprintf(ssid, sizeof(ssid), "RidenLink-%06x", ESP.getChipId());
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect(false);
  if (!WiFi.softAP(ssid, password)) { WiFi.mode(WIFI_OFF); state = "setup_unavailable"; return; }
  uint8_t token[16];
  ESP.random(token, sizeof(token));
  for (size_t i = 0; i < sizeof(token); ++i) snprintf(csrf + i*2, 3, "%02x", token[i]);
  setupServer.reset(new ESP8266WebServer(80));
  setupServer->on("/", HTTP_GET, setupPage);
  setupServer->on("/", HTTP_POST, []() {
    if (!fromAP() || setupServer->arg("token") != csrf || setupServer->arg("password").length() < 8) { setupResponse(403, F("Forbidden")); return; }
    if (!setupServer->hasArg("ssid") || !setupServer->hasArg("password") || !setupServer->hasArg("hostname") ||
        !networkChange(setupServer->arg("ssid").c_str(), setupServer->arg("password").c_str(), setupServer->arg("hostname").c_str())) {
      setupResponse(400, F("Invalid configuration or test already running. <a href=/>Back</a>")); return;
    }
    setupResponse(202, F("Ověřuji síť. Po připojení se modul restartuje. <a href=/>Zkontrolovat stav</a>"));
    setupServer->client().flush(ResponseGraceMs);
    networkResponseSent();
  });
  setupServer->begin();
  setupActive = true;
  WiFi.scanNetworks(true);
}

#if RIDEN_BENCH
void command(char* line) {
  if (!strcmp(line, "RL?")) {
    Serial.printf("RL1 %s %06x %s\n", RIDEN_VERSION, ESP.getChipId(), WiFi.localIP().toString().c_str());
    return;
  }
  if (strncmp(line, "RL1\t", 4)) return;
  char* name = line+4;
  char* pass = strchr(name,'\t');
  if (!pass) return;
  *pass++ = 0;
  if (strchr(pass,'\t') || !networkChange(name, pass, networkHostname())) {
    Serial.println("RL1 SAVE FAILED");
  }
}
#endif
}

const char* networkHostname() { return configured ? active.hostname : RIDEN_HOSTNAME; }
const char* networkSsid() { return configured ? active.ssid : ""; }
const char* networkState() { return state; }
bool networkSetupActive() { return setupActive; }
bool networkTestActive() { return testing || queued || rebooting; }
bool networkChangeQueued() { return queued; }
void networkResponseSent() { if (queued) queuedAt = millis(); }
bool networkChange(const char* ssid, const char* password, const char* hostname) {
  if (networkTestActive() || !storageReady || (!password && !configured)) return false;
  if (!makeNetwork(candidate, ssid, password ? password : active.password, hostname)) return false;
  queued = true;
  queuedAt = millis();
  state = "testing";
  return true;
}
void networkBegin() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  storageReady = mountVolume();
  if (!storageReady) {
    state = "storage_error";
#ifdef RIDEN_MIGRATE_070
    // A one-time bridge from a known legacy installation can still offer
    // service OTA if an unrelated filesystem occupies the proposed volume.
    const bool permitLegacy = true;
#else
    const bool permitLegacy = freshVolume;
#endif
    if (permitLegacy && loadLegacy(active)) { configured = true; connectTo(active); }
    return;
  }
  if (networkFS.exists(Current)) {
    if (!readNetwork(Current, active)) { state = "storage_error"; return; }
  } else if (loadLegacy(active) || makeNetwork(active, RIDEN_WIFI_SSID, RIDEN_WIFI_PASSWORD, RIDEN_HOSTNAME)) {
    // Legacy credentials were previously approved. Preserve connectivity even
    // if the new flash write fails. The EEPROM remains available next boot.
    if (!saveNetwork(active)) state = "storage_error";
  } else {
    startSetup();
    return;
  }
  configured = true;
  if (strcmp(state, "storage_error")) state = "configured";
  connectTo(active);
}
void networkHandle() {
#if RIDEN_BENCH
  static char line[106];
  static size_t length = 0;
  for (int i=0; i<128 && Serial.available(); ++i) {
    const int ch = Serial.read();
    if (ch == '\n') {
      if (length < sizeof(line)) { line[length] = 0; command(line); }
      memset(line,0,sizeof(line));
      length = 0;
    } else if (ch <= 0 || ch == '\r') length = sizeof(line);
    else if (length < sizeof(line)) line[length++] = char(ch);
  }
#endif
  if (setupActive) setupServer->handleClient();
  if (rebooting) {
    if (uint32_t(millis()-started) >= 700) ESP.restart();
    return;
  }
  if (queued) {
    if (uint32_t(millis()-queuedAt) < ResponseGraceMs) return;
    queued = false;
    testing = true;
    settling = false;
    if (setupActive) WiFi.scanDelete();
    connectTo(candidate, setupActive);
    started = millis();
    return;
  }
  if (testing) {
    if (WiFi.status() == WL_CONNECTED && WiFi.localIP().isSet() && WiFi.SSID() == candidate.ssid) {
      if (!settling) { settling = true; connectedSince = millis(); }
      if (uint32_t(millis()-connectedSince) >= 3000) {
        if (!saveNetwork(candidate)) { failCandidate("storage_error"); return; }
#if RIDEN_BENCH
        Serial.println("RL1 SAVED");
#endif
        state = "configured";
        active = candidate;
        configured = true;
        rebooting = true;
        started = millis();
        return;
      }
    } else settling = false;
    if (uint32_t(millis()-started) >= 35000) {
#if RIDEN_BENCH
      Serial.println("RL1 SAVE FAILED");
#endif
      failCandidate("reverted");
    }
    return;
  }
  if (configured && WiFi.status()!=WL_CONNECTED && uint32_t(millis()-lastRetry)>30000) {
    lastRetry = millis();
    WiFi.reconnect();
  }
}

// Store preferences on the existing network volume without changing its layout.
// Never persist running time or write on a periodic NTP synchronization.
namespace {
struct ClockPrefs {
  char server[128];
  char zone[24];
  uint32_t checksum;
};
bool readClockPrefs(const char* path, ClockPrefs& prefs) {
  if (!storageReady) return false;
  File file = networkFS.open(path, "r");
  return file && file.size() == sizeof(prefs) &&
      file.read(reinterpret_cast<uint8_t*>(&prefs), sizeof(prefs)) == sizeof(prefs) &&
      !prefs.server[127] && !prefs.zone[23] &&
      prefs.checksum == riden::networkChecksum(&prefs, offsetof(ClockPrefs, checksum));
}
}
bool loadClockConfig(String& server, String& zone) {
  ClockPrefs prefs{};
  if (!readClockPrefs("/clock", prefs)) return false;
  server = prefs.server;
  zone = prefs.zone;
  return true;
}
bool storeClockConfig(const String& server, const String& zone) {
  ClockPrefs prefs{}, check{};
  if (!storageReady || server.length() >= sizeof(prefs.server) || zone.length() >= sizeof(prefs.zone)) return false;
  strcpy(prefs.server, server.c_str());
  strcpy(prefs.zone, zone.c_str());
  prefs.checksum = riden::networkChecksum(&prefs, offsetof(ClockPrefs, checksum));
  if (readClockPrefs("/clock", check) && !memcmp(&prefs, &check, sizeof(prefs))) return true;
  File file = networkFS.open("/clock-tmp", "w");
  if (!file) return false;
  const bool written = file.write(reinterpret_cast<const uint8_t*>(&prefs), sizeof(prefs)) == sizeof(prefs);
  file.close();
  return written && readClockPrefs("/clock-tmp", check) && !memcmp(&prefs, &check, sizeof(prefs)) &&
         networkFS.rename("/clock-tmp", "/clock");
}


bool loadLabConfig(bool& scpi, bool& modbus) {
  scpi = modbus = false;
  return storageReady && riden::loadLabConfigRecord(networkFS, scpi, modbus);
}

bool storeLabConfig(bool scpi, bool modbus) {
  return storageReady && riden::storeLabConfigRecord(networkFS, scpi, modbus);
}
