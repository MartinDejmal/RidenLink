#pragma once
// Included once in the HTTP namespace. No path from either parser to a UART
// or a controller. A connection owns its parser, error queue and time budget.
template<class Session>
struct LabListener {
  const uint16_t port;
  WiFiServer listener;
  WiFiClient client;
  Session session;
  uint32_t queries = 0, errors = 0, lastByte = 0, frameStart = 0, retryAt = 0;
  bool active = false, listening = false;
  explicit LabListener(uint16_t p) : port(p), listener(p) {}

  void drop() {
    if (active) client.stop(1);
    client = WiFiClient();
    active = false;
    session.reset();
  }

  void tick(bool enabled, uint32_t now) {
    if (!enabled) {
      if (active) drop();
      if (listening) listener.stop();
      listening = false;
      retryAt = 0;
      return;
    }
    if (!listening) {
      if (retryAt && int32_t(now - retryAt) < 0) return;
      listener.begin(port, 1);
      listening = listener.status() != 0;
      if (!listening) { ++errors; retryAt = now + 5000; return; }
    }
    if (active && (!client.connected() || now - lastByte >= 60000 ||
                   (session.pending() && now - frameStart >= 3000))) {
      if (session.pending()) ++errors;
      drop();
    }
    if (listener.hasClient()) {
      WiFiClient next = listener.accept();
      if (active || !next.connected()) { next.stop(1); ++errors; }
      else {
        client = next;
        client.setNoDelay(true);
        client.setTimeout(20);
        active = true;
        lastByte = now;
      }
    }
    if (!active || !client.available()) return;
    // At most one reply and 64 bytes of input per loop. No waiting for data.
    lab::Cache cache{};
    cache.version = RIDEN_VERSION;
    if (poller.controlFresh(now)) {
      cache.snapshot = poller.snapshot();
      cache.fastFresh = cache.settingsFresh = cache.slowFresh = true;
    }
    lab::Response response{};
    for (unsigned i = 0; i < 64 && client.available(); ++i) {
      const int byte = client.read();
      if (byte < 0) break;
      if (!session.pending()) frameStart = now;
      lastByte = now;
      const auto step = session.push(uint8_t(byte), cache, response);
      if (response.error) ++errors;
      if (step == lab::FeedResult::Close) { drop(); break; }
      if (step == lab::FeedResult::Reply) {
        ++queries;
        if (!response.size || response.size > sizeof(response.bytes) ||
            client.availableForWrite() < int(response.size) ||
            client.write(response.bytes, response.size) != response.size) {
          ++errors;
          drop();
        }
        break;
      }
    }
  }
};
LabListener<lab::ScpiSession> scpiPort(5025);
LabListener<lab::ModbusSession> modbusPort(502);

void labDiagnostics(JsonDocument& doc) {
  doc["scpi_listening"] = scpiPort.listening;
  doc["scpi_clients"] = unsigned(scpiPort.active);
  doc["scpi_queries"] = scpiPort.queries;
  doc["scpi_errors"] = scpiPort.errors;
  doc["modbus_listening"] = modbusPort.listening;
  doc["modbus_clients"] = unsigned(modbusPort.active);
  doc["modbus_queries"] = modbusPort.queries;
  doc["modbus_errors"] = modbusPort.errors;
}

void serviceLab() {
  const bool ready = online && WiFi.status() == WL_CONNECTED && !restartQueued &&
    !networkChangeQueued() && !networkTestActive() && !networkSetupActive() &&
    !riden::otaBusy() && riden::installationSaved() && !strcmp(networkState(),"configured");
  scpiPort.tick(ready && labScpiEnabled(), millis());
  modbusPort.tick(ready && labModbusEnabled(), millis());
}
