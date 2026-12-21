#pragma once
// Included once by main.cpp. All hardware and HTTP work runs on the main loop.


char bootId[17]{};
bool restartQueued = false;
uint32_t restartAt = 0;

bool verifiedOff() {
  if (networkSetupActive() || networkTestActive() || restartQueued) return false;
#if RIDEN_BAUD && !RIDEN_FIXTURE
  // A blocking upload can take several seconds. Never reuse the pre-upload
  // snapshot to decide whether it is still safe to commit the new sketch.
  if (!poller.readyForHandoff(millis()) || !memoryReader.readyForHandoff() ||
      !poller.hasSnapshot()) return false;
  const auto serial = poller.snapshot().serial;
  riden::WriteSession check(transport, []()->uint32_t{return millis();}, [](){yield();}, RIDEN_UNIT);
  riden::Snapshot live{};
  const uint32_t start = millis();
  if (!check.read(live) || millis()-start >= 3000 || !riden::supportsMemories(live) ||
      live.serial != serial || !poller.adopt(live, millis(), millis()-start)) return false;
  sample();
  return !live.outputEnabled && !live.protectionState && !live.outputVoltageMv &&
         !live.outputCurrentMa && !live.outputPowerMw;
#else
  return true; // no physical power supply in these builds
#endif
}

void maintenanceRoutes() {
  uint8_t nonce[8];
  ESP.random(nonce, sizeof(nonce));
  for (size_t i = 0; i < sizeof(nonce); ++i) snprintf(bootId+i*2, 3, "%02x", nonce[i]);
  riden::webOtaBegin(server, [](const String& cookie, const String& origin, const String& hostName,
                               const String& csrf, const String& authorization) {
    return riden::installationSaved() && !strcmp(networkState(), "configured") && permissions.authorizeUpload(cookie,origin,hostName,csrf,authorization);
  }, verifiedOff);

  server.on("/api/v1/clock", HTTP_GET, []() {
    noStore();
    if (!permissions.requireAdmin(false)) return;
    server.send(200, "application/json", riden::clockJson());
  });
  server.on("/api/v1/clock", HTTP_POST, []() {
    noStore();
    if (!permissions.requireAdmin(true)) return;
    StaticJsonDocument<384> input;
    if (!permissions.readObject(input)) return;
    const auto host = input["ntpServer"].as<JsonString>();
    const auto zone = input["timeZone"].as<JsonString>();
    const bool sync = input.size()==1 && input["utc"].is<uint32_t>();
    const bool config = input.size()==2 && host && zone && host.size()<128 && zone.size()<24 &&
        strlen(host.c_str())==host.size() && strlen(zone.c_str())==zone.size();
    if (!sync && !config) return server.send(400,"application/json","{\"error\":\"invalid_clock\"}");
    if (!verifiedOff()) return server.send(409,"application/json","{\"error\":\"output_not_verified_off\"}");
    if (!(sync ? riden::clockSetUtc(input["utc"].as<uint32_t>()) :
                 riden::clockConfigure(host.c_str(), zone.c_str())))
      return server.send(400,"application/json","{\"error\":\"clock_rejected\"}");
    server.send(200, "application/json", riden::clockJson());
  });

  server.on("/api/v1/clock/panel", HTTP_POST, []() {
    noStore();
    if (!permissions.requireAdmin(true)) return;
    StaticJsonDocument<64> input;
    if (!permissions.readObject(input)) return;
    if (input.size()) return server.send(400,"application/json","{\"error\":\"invalid_clock\"}");
#if RIDEN_BAUD && !RIDEN_FIXTURE
    if (!poller.hasSnapshot() || !riden::supportsMemories(poller.snapshot()))
      return server.send(503,"application/json","{\"error\":\"panel_clock_unavailable\"}");
    if (!verifiedOff()) {
      // A failed fresh identity read may have left late bytes in RX.
      if (poller.readyForHandoff(millis()) && memoryReader.readyForHandoff()) memoryReader.recover();
      return server.send(409,"application/json","{\"error\":\"output_not_verified_off\"}");
    }
    riden::PanelClock clock{};
    if (memoryReader.readPanelClock(poller.snapshot(), clock) != riden::Error::None)
      return server.send(502,"application/json","{\"error\":\"panel_clock_read_failed\"}");
    StaticJsonDocument<192> doc;
    doc["year"] = clock.year;
    doc["month"] = clock.month;
    doc["day"] = clock.day;
    doc["hour"] = clock.hour;
    doc["minute"] = clock.minute;
    doc["second"] = clock.second;
    String body;
    serializeJson(doc,body);
    server.send(200,"application/json",body);
#else
    server.send(503,"application/json","{\"error\":\"panel_clock_unavailable\"}");
#endif
  });

  server.on("/api/v1/network", HTTP_GET, []() {
    noStore();
    if (!permissions.requireAdmin(false)) return;
    StaticJsonDocument<512> doc;
    doc["ssid"] = networkSsid();
    doc["hostname"] = networkHostname();
    doc["state"] = networkState();
    doc["ip"] = WiFi.localIP().toString();
    doc["mask"] = WiFi.subnetMask().toString();
    doc["gateway"] = WiFi.gatewayIP().toString();
    doc["mac"] = WiFi.macAddress();
    String body;
    serializeJson(doc,body);
    server.send(200,"application/json",body);
  });
  server.on("/api/v1/networks", HTTP_GET, []() {
    noStore();
    if (!permissions.requireAdmin(false)) return;
    if (!verifiedOff()) return server.send(409,"application/json","{\"error\":\"output_not_verified_off\"}");
    const int count = WiFi.scanComplete();
    if (count < 0) {
      if (count != WIFI_SCAN_RUNNING && WiFi.scanNetworks(true) != WIFI_SCAN_RUNNING)
        return server.send(503,"application/json","{\"error\":\"scan_failed\"}");
      return server.send(202,"application/json","{\"scanning\":true}");
    }
    DynamicJsonDocument doc(2048);
    auto list = doc.createNestedArray("networks");
    for (int i=0; i<count && i<16; ++i) {
      auto entry = list.createNestedObject();
      entry["ssid"] = WiFi.SSID(i);
      entry["rssi"] = WiFi.RSSI(i);
    }
    WiFi.scanDelete();
    if (doc.overflowed()) return server.send(503,"application/json","{\"error\":\"low_memory\"}");
    String body;
    serializeJson(doc,body);
    server.send(200,"application/json",body);
  });
  server.on("/api/v1/network", HTTP_POST, []() {
    noStore();
    if (!permissions.requireAdmin(true)) return;
    StaticJsonDocument<512> input;
    if (!permissions.readObject(input)) return;
    auto ssid = input["ssid"].as<JsonString>();
    auto pass = input["password"].as<JsonString>();
    auto name = input["hostname"].as<JsonString>();
    if (!ssid || !name || !pass || input.size()!=3 || strlen(ssid.c_str())!=ssid.size() ||
        strlen(name.c_str())!=name.size() || strlen(pass.c_str())!=pass.size() ||
        (!pass.size() && strcmp(ssid.c_str(), networkSsid())))
      return server.send(400,"application/json","{\"error\":\"invalid_network\"}");
    if (!verifiedOff()) return server.send(409,"application/json","{\"error\":\"output_not_verified_off\"}");
    if (!networkChange(ssid.c_str(), pass.size() ? pass.c_str() : nullptr, name.c_str()))
      return server.send(400,"application/json","{\"error\":\"invalid_network\"}");
    server.send(202,"application/json","{\"ok\":true}");
    server.client().flush(1000);
    networkResponseSent();
  });
  server.on("/api/v1/restart", HTTP_POST, []() {
    noStore();
    if (!permissions.requireAdmin(true)) return;
    StaticJsonDocument<96> input;
    if (!permissions.readObject(input)) return;
    if (input.size()!=1 || !input["confirm"].is<bool>() || !input["confirm"].as<bool>())
      return server.send(400,"application/json","{\"error\":\"confirmation_required\"}");
    if (!verifiedOff()) return server.send(409,"application/json","{\"error\":\"output_not_verified_off\"}");
    restartAt = millis() + 500;
    restartQueued = true;
    server.send(202,"application/json","{\"ok\":true}");
  });
}
