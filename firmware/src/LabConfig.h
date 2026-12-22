#pragma once
// Included once by main.cpp after Maintenance.h.

bool labScpi = false, labModbus = false, labStorageOk = false;

// Runtime listeners consult these flags on every iteration.
bool labScpiEnabled() { return labScpi; }
bool labModbusEnabled() { return labModbus; }
void labDiagnostics(JsonDocument& doc);

void labConfigBegin() {
  labStorageOk = loadLabConfig(labScpi, labModbus);
#if RIDEN_BAUD && !RIDEN_FIXTURE
  // A configuration from an old installation must never expose services
  // after the installation record was erased.
  if (!riden::installationSaved()) {
    if (labScpi || labModbus) labStorageOk = storeLabConfig(false, false);
    labScpi = labModbus = false;
  }
#endif
}

void sendLabConfig() {
  StaticJsonDocument<832> doc;
  doc["scpi"] = labScpi;
  doc["modbus_tcp"] = labModbus;
  doc["storage_ok"] = labStorageOk;
  doc["scpi_port"] = 5025;
  doc["modbus_tcp_port"] = 502;
  labDiagnostics(doc);
  if (doc.overflowed()) return server.send(503, "application/json", "{\"error\":\"protocol_diagnostics_full\"}");
  String result;
  serializeJson(doc, result);
  server.send(200, "application/json", result);
}

void labConfigRoutes() {
  server.on("/api/v1/protocols", HTTP_GET, []() {
    noStore();
    if (permissions.requireAdmin(false)) sendLabConfig();
  });
  server.on("/api/v1/protocols", HTTP_PUT, []() {
    noStore();
    if (!permissions.requireAdmin(true)) return;
    const auto who = permissions.identity();
    const String body = server.arg("plain");
    StaticJsonDocument<256> doc;
    if (!permissions.readObject(doc)) return;
    if (doc.size() != 5 ||
        !riden::control::CommandShape{}.matches(body.c_str(), body.length(), 5, 0) ||
        !doc["confirm"].is<bool>() || !doc["confirm"].as<bool>() ||
        !doc["scpi"].is<bool>() || !doc["modbus_tcp"].is<bool>() ||
        !doc["previous_scpi"].is<bool>() || !doc["previous_modbus_tcp"].is<bool>())
      return server.send(400, "application/json", "{\"error\":\"invalid_protocols\"}");
    if (doc["previous_scpi"].as<bool>() != labScpi || doc["previous_modbus_tcp"].as<bool>() != labModbus)
      return server.send(409, "application/json", "{\"error\":\"conflict\"}");
    if (riden::otaBusy() || !verifiedOff())
      return server.send(409, "application/json", "{\"error\":\"output_not_verified_off\"}");
    if (!permissions.isActive(who.id))
      return server.send(403, "application/json", "{\"error\":\"revoked\"}");
    const bool scpi = doc["scpi"].as<bool>(), modbus = doc["modbus_tcp"].as<bool>();
#if RIDEN_BAUD && !RIDEN_FIXTURE
    if ((scpi || modbus) && !riden::installationSaved())
      return server.send(503, "application/json", "{\"error\":\"protocol_storage_failed\"}");
#endif
    // Stop access even if the storage mutation fails. The main loop may start
    // a listener only after the new configuration was verified on disk.
    labScpi = labModbus = false;
    labStorageOk = storeLabConfig(scpi, modbus);
    if (!labStorageOk)
      return server.send(503, "application/json", "{\"error\":\"protocol_storage_failed\"}");
    labScpi = scpi;
    labModbus = modbus;
    sendLabConfig();
  });
}
