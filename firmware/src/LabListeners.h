#pragma once
// Included once in the HTTP namespace. No path from either parser to a UART
// or a controller. A connection owns its parser, error queue and time budget.
template<class Session>
struct LabListener {
  const uint16_t port;
  WiFiServer listener;
  WiFiClient client;
  Session session;
  struct Faults {
    uint32_t bind = 0, vanished = 0, busySame = 0, busyOther = 0;
    uint32_t incomplete = 0, timeout = 0, invalid = 0, stale = 0, send = 0;
    uint32_t total() const {
      return bind + vanished + busySame + busyOther + incomplete + timeout + invalid + stale + send;
    }
  } faults;
  uint32_t accepted = 0;
  uint32_t queries = 0, lastByte = 0, frameStart = 0, retryAt = 0;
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
      if (!listening) { ++faults.bind; retryAt = now + 5000; return; }
    }
    if (active && (!client.connected() || now - lastByte >= 60000 ||
                   (session.pending() && now - frameStart >= 3000))) {
      if (session.pending()) {
        if (now - frameStart >= 3000) ++faults.timeout;
        else ++faults.incomplete;
      }
      drop();
    }
    if (listener.hasClient()) {
      WiFiClient next = listener.accept();
      if (active || !next.connected()) {
        if (!next.connected()) ++faults.vanished;
        else if (client.remoteIP() == next.remoteIP()) ++faults.busySame;
        else ++faults.busyOther;
        next.stop(1);
      } else {
        ++accepted;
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
      if (response.stale) ++faults.stale;
      else if (response.error) ++faults.invalid;
      if (step == lab::FeedResult::Close) { drop(); break; }
      if (step == lab::FeedResult::Reply) {
        ++queries;
        if (!response.size || response.size > sizeof(response.bytes) ||
            client.availableForWrite() < int(response.size) ||
            client.write(response.bytes, response.size) != response.size) {
          ++faults.send;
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
  doc["scpi_errors"] = scpiPort.faults.total();
  doc["scpi_accepted"] = scpiPort.accepted;
  doc["scpi_bind"] = scpiPort.faults.bind;
  doc["scpi_vanished"] = scpiPort.faults.vanished;
  doc["scpi_incomplete"] = scpiPort.faults.incomplete;
  doc["scpi_timeout"] = scpiPort.faults.timeout;
  doc["scpi_invalid"] = scpiPort.faults.invalid;
  doc["scpi_stale"] = scpiPort.faults.stale;
  doc["scpi_send"] = scpiPort.faults.send;
  doc["scpi_busy_same"] = scpiPort.faults.busySame;
  doc["scpi_busy_other"] = scpiPort.faults.busyOther;
  doc["modbus_listening"] = modbusPort.listening;
  doc["modbus_clients"] = unsigned(modbusPort.active);
  doc["modbus_queries"] = modbusPort.queries;
  doc["modbus_errors"] = modbusPort.faults.total();
  doc["modbus_accepted"] = modbusPort.accepted;
  doc["modbus_bind"] = modbusPort.faults.bind;
  doc["modbus_vanished"] = modbusPort.faults.vanished;
  doc["modbus_incomplete"] = modbusPort.faults.incomplete;
  doc["modbus_timeout"] = modbusPort.faults.timeout;
  doc["modbus_invalid"] = modbusPort.faults.invalid;
  doc["modbus_stale"] = modbusPort.faults.stale;
  doc["modbus_send"] = modbusPort.faults.send;
  doc["modbus_busy_same"] = modbusPort.faults.busySame;
  doc["modbus_busy_other"] = modbusPort.faults.busyOther;
}

void serviceLab() {
  const bool ready = online && WiFi.status() == WL_CONNECTED && !restartQueued &&
    !networkChangeQueued() && !networkTestActive() && !networkSetupActive() &&
    !riden::otaBusy() && riden::installationSaved() && !strcmp(networkState(),"configured");
  scpiPort.tick(ready && labScpiEnabled(), millis());
  modbusPort.tick(ready && labModbusEnabled(), millis());
}
