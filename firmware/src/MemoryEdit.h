#pragma once
// Included once inside main.cpp, after MemoryRoutes.h and Maintenance.h.

bool memoryEditAllowed() {
#if RIDEN_WRITE_SETTINGS && defined(LIVE_CONTROL)
  if (!canReadMemory() || !device::valid() || device::controller->uncertain() ||
      device::controller->pending()) return false;
  const auto& s = poller.snapshot();
  return !s.outputEnabled && !s.protectionState && !s.outputVoltageMv &&
         !s.outputCurrentMa && !s.outputPowerMw;
#else
  return false;
#endif
}

#if RIDEN_WRITE_SETTINGS && defined(LIVE_CONTROL)
bool settingsError(int status, const char* error) {
  server.send(status, "application/json", String("{\"error\":\"") + error + "\"}");
  return false;
}

bool settingsCommand(const String& body, JsonDocument& doc, size_t expectedFields) {
  if (body.length() > 768) return settingsError(413, "size");
  if (!server.header("Content-Type").startsWith("application/json"))
    return settingsError(415, "content_type");
  if (!riden::control::parseSettingsCommand(body.c_str(), body.length(), doc, expectedFields))
    return settingsError(400, "invalid");
  return true;
}

bool settingsContext(const JsonDocument& doc, const riden::AccessIdentity& who) {
  device::sync(permissions);
  if (!who.canWrite() || !permissions.isActive(who.id)) return settingsError(403, "denied");
  if (doc["epoch"] != device::epoch ||
      doc["request_id"].as<uint32_t>() != device::controller->lastRequestId(who.id) + 1)
    return settingsError(409, "replay");
  if (!memoryEditAllowed() || !verifiedOff()) return settingsError(409, "output_not_verified_off");
  if (doc["revision"].as<uint32_t>() != device::controller->state().revision)
    return settingsError(409, "conflict");
  if (!permissions.isActive(who.id)) return settingsError(403, "revoked");
  return true;
}

// The existing control epoch doubles as a one-use settings command token.
// Rotate before dispatch, including on failure, and invalidate any verified SET.
void settingsInvalidate() {
  device::controller->revokeAll();
  device::rotateEpoch();
}

bool readEditSlot(const JsonDocument& doc, bool memory, bool previous, riden::MemorySlot& slot) {
  static const char* const fields[] = {"voltage_mv", "current_ma", "ovp_mv", "ocp_ma", "opp_mw"};
  uint32_t values[5]{};
  for (size_t i = memory ? 0 : 2; i < 5; ++i) {
    char key[32];
    snprintf(key, sizeof(key), "%s%s", previous ? "previous_" : "", fields[i]);
    if (!doc[key].is<uint32_t>()) return false;
    values[i] = doc[key].as<uint32_t>();
  }
  slot = {values[0], values[1], values[2], values[3], values[4]};
  return true;
}

bool sameEditSlot(const riden::MemorySlot& a, const riden::MemorySlot& b) {
  return a.voltageMv == b.voltageMv && a.currentMa == b.currentMa &&
         a.ovpMv == b.ovpMv && a.ocpMa == b.ocpMa && a.oppMw == b.oppMw;
}

bool validEditSlot(const riden::MemorySlot& s) {
  using namespace riden::control;
  return s.voltageMv <= MaxVoltageMv && s.currentMa <= 6100 &&
         s.ovpMv && s.ovpMv <= 62000 && s.ocpMa && s.ocpMa <= 6200 &&
         s.oppMw <= MaxVoltageMv * MaxCurrentMa / 1000 &&
         s.voltageMv % 10 == 0 && s.ovpMv % 10 == 0 && s.oppMw % 10 == 0 &&
         s.voltageMv <= s.ovpMv && s.currentMa <= s.ocpMa &&
         (!s.oppMw || uint64_t(s.voltageMv) * s.currentMa <= uint64_t(s.oppMw) * 1000);
}
#endif

void memoryEdit(int selected) {
  noStore();
  if (!permissions.requireWrite()) return;
#if RIDEN_WRITE_SETTINGS && defined(LIVE_CONTROL)
  const auto who = permissions.identity();
  const bool memory = selected > 0;
  const char* label = memory ? "memory_write" : "protection_write";
  StaticJsonDocument<1024> doc;
  if (!settingsCommand(server.arg("plain"), doc, memory ? 14 : 10)) return;
  riden::MemorySlot previous{}, desired{};
  if (!readEditSlot(doc, memory, true, previous) || !readEditSlot(doc, memory, false, desired))
    return (void)settingsError(400, "fields");
  if (!settingsContext(doc, who)) return;
  const auto before = poller.snapshot();
  if (memory) {
    riden::MemoryBank bank{};
    if (memoryReader.read(before, bank) != riden::Error::None)
      return (void)settingsError(502, "memory_read_failed");
    if (!sameEditSlot(previous, bank.slots[selected]))
      return (void)settingsError(409, "conflict");
  } else {
    previous.voltageMv = desired.voltageMv = before.setVoltageMv;
    previous.currentMa = desired.currentMa = before.setCurrentMa;
    if (!sameEditSlot(previous, {before.setVoltageMv, before.setCurrentMa,
                                before.ovpMv, before.ocpMa, before.oppMw}))
      return (void)settingsError(409, "conflict");
  }
  if (!validEditSlot(desired)) return (void)settingsError(409, "unsafe");
  if (!permissions.isActive(who.id)) return (void)settingsError(403, "revoked");
  const auto requestId = doc["request_id"].as<uint32_t>();
  settingsInvalidate();
  const auto outcome = memory ? memoryReader.writeMemory(before, selected, previous, desired) :
    memoryReader.writeProtections(before, desired.ovpMv, desired.ocpMa, desired.oppMw);
  // A fresh poll must reestablish the control state, even after a timeout.
  device::controller->observe({});
  const bool verified = memoryReader.readyForHandoff() && verifiedOff();
  if (!verified) device::controller->observe({});
  if (!verified || outcome != riden::WriteOutcome::Acknowledged) {
    const char* error = (!verified || outcome == riden::WriteOutcome::Unknown) ? "uncertain" : "rejected";
    device::logEvent(who.id, requestId, label, 409, error);
    return (void)settingsError(409, error);
  }
  device::logEvent(who.id, requestId, label, 200, "applied");
  server.send(200, "application/json", "{\"result\":\"applied\"}");
#else
  (void)selected;
  server.send(403, "application/json", "{\"error\":\"control_disabled\"}");
#endif
}

void memoryEditRoutes() {
  static const char* const paths[] = {
    "/api/v1/memories/1", "/api/v1/memories/2", "/api/v1/memories/3",
    "/api/v1/memories/4", "/api/v1/memories/5", "/api/v1/memories/6",
    "/api/v1/memories/7", "/api/v1/memories/8", "/api/v1/memories/9"
  };
  for (int i = 0; i < 9; ++i) server.on(paths[i], HTTP_PUT, [i](){ memoryEdit(i + 1); });
  server.on("/api/v1/protection", HTTP_PUT, [](){ memoryEdit(-1); });
}
