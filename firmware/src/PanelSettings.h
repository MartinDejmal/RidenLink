#pragma once
// Admin session only. These operations are independent of ESP time and NTP.
void getPanelSettings() {
  noStore();
  if (!permissions.requireAdmin(false)) return;
  if (!memoryEditAllowed() || !verifiedOff())
    return (void)settingsError(409, "output_not_verified_off");
  riden::PanelSettings value{};
  if (memoryReader.readPanelSettings(poller.snapshot(), value) != riden::Error::None)
    return (void)settingsError(502, "panel_read_failed");
  StaticJsonDocument<128> doc;
  doc["brightness"] = value.brightness;
  doc["muted"] = value.muted;
  doc["language"] = value.language;
  doc["logo"] = value.logo;
  String result;
  serializeJson(doc, result);
  server.send(200, "application/json", result);
}

void putPanelSettings(bool rtc) {
  noStore();
  if (!permissions.requireAdmin(true)) return;
#if !RIDEN_EXPERIMENTAL_PANEL_WRITE
  // Isolate the unresolved connectivity loss during a panel write on rc1.
  return (void)settingsError(403, "panel_write_disabled");
#endif
  const auto who = permissions.identity();
  StaticJsonDocument<768> doc;
  if (!settingsCommand(server.arg("plain"), doc, rtc ? 10 : 12)) return;
  riden::PanelClock clock{};
  riden::PanelSettings before{}, after{};
  if (rtc) {
    for (const char* k : {"year","month","day","hour","minute","second"})
      if (!doc[k].is<uint16_t>()) return (void)settingsError(400,"fields");
    clock = {doc["year"].as<uint16_t>(),doc["month"].as<uint16_t>(),doc["day"].as<uint16_t>(),
             doc["hour"].as<uint16_t>(),doc["minute"].as<uint16_t>(),doc["second"].as<uint16_t>()};
  } else {
    for (const char* k : {"brightness","language","previous_brightness","previous_language"})
      if (!doc[k].is<uint16_t>()) return (void)settingsError(400,"fields");
    for (const char* k : {"logo","muted","previous_logo","previous_muted"})
      if (!doc[k].is<bool>()) return (void)settingsError(400,"fields");
    before = {doc["previous_brightness"],doc["previous_muted"],doc["previous_language"],doc["previous_logo"]};
    after = {doc["brightness"],doc["muted"],doc["language"],doc["logo"]};
  }
  if (!settingsContext(doc, who)) return;
  settingsInvalidate();
  const auto outcome = rtc ? memoryReader.writePanelClock(poller.snapshot(),clock) :
    memoryReader.writePanelSettings(poller.snapshot(),before,after);
  device::controller->observe({});
  const bool verified = memoryReader.readyForHandoff() && verifiedOff();
  const bool ok = verified && outcome == riden::WriteOutcome::Acknowledged;
  const char* reason = outcome == riden::WriteOutcome::Rejected ? "rejected" : "uncertain";
  device::logEvent(who.id,doc["request_id"].as<uint32_t>(),rtc ? "rtc_write" : "panel_write",
                   ok ? 200 : 409,ok ? "applied" : reason);
  if (!ok) return (void)settingsError(409,reason);
  server.send(200,"application/json","{\"ok\":true}");
}

void panelSettingsRoutes() {
  server.on("/api/v1/panel",HTTP_GET,getPanelSettings);
  server.on("/api/v1/panel",HTTP_PUT,[](){ putPanelSettings(false); });
  server.on("/api/v1/clock/panel",HTTP_PUT,[](){ putPanelSettings(true); });
}
