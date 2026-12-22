#include <Arduino.h>
#include "ReadBudget.h"
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "OtaService.h"
#include "Network.h"
#include "ApiJson.h"
#include "PollStartup.h"
#include "riden_build.h"
#include "riden_config.h"
#include "riden_web.h"
#ifdef ARDUINO
#include "Access.h"
#include "ClockService.h"
#include "WebOta.h"
#include "Installation.h"
#include <RidenWriteSession.h>
#endif
#if defined(RIDEN_WRITE_SETPOINTS) || defined(RIDEN_WRITE_OUTPUT)
#if !RIDEN_BAUD || RIDEN_SIM || RIDEN_FIXTURE || RIDEN_BENCH || RIDEN_UNIT != 1
#error Physical control requires dedicated unit 1 UART
#endif
#define LIVE_CONTROL 1
#include <RidenWriteSession.h>
#endif

#ifdef RIDEN_WRITE_TEST
#if RIDEN_BAUD || RIDEN_BENCH || RIDEN_FIXTURE || !RIDEN_SIM
#error Control lab cannot be connected to UART
#endif
#include "ControlLab.h"
bool labPassed = false;
#endif

#if RIDEN_SIM || RIDEN_BAUD
#include <RidenModbus.h>
#include <RidenMemories.h>

#if RIDEN_BAUD
class UartTransport final : public riden::Transport {
public:
  bool send(const uint8_t* bytes, size_t length) override {
    if (!bytes || length != 8 || bytes[0]!=RIDEN_UNIT) return false;
    if (bytes[1] == 3) {
      if (!riden::allowedRead(uint16_t(bytes[2]) << 8 | bytes[3], uint16_t(bytes[4]) << 8 | bytes[5]) ||
          riden::crc16(bytes,6) != (uint16_t(bytes[7]) << 8 | bytes[6])) return false;
    } else {
#ifdef LIVE_CONTROL
      if (!riden::allowedWriteRequest(bytes,length)) return false;
#else
      return false;
#endif
    }
    return Serial.write(bytes, length) == length;
  }
  int receive() override { return Serial.read(); }
};
UartTransport transport;
#else
#include <RidenSimulator.h>
riden::SimulatorTransport transport;
#endif
#if RIDEN_POLL_FAST && RIDEN_BAUD == 115200 && !RIDEN_FIXTURE
riden::Poller poller(transport, RIDEN_UNIT, 1000, 250, 5, true);
#else
riden::Poller poller(transport, RIDEN_UNIT);
#endif
#if RIDEN_SIM || RIDEN_FIXTURE
#define DATA_SOURCE "simulator"
#else
#define DATA_SOURCE "uart"
#endif
#else
#define DATA_SOURCE "disabled"
#endif

#ifdef LIVE_CONTROL
#include "DeviceControl.h"
#ifdef RIDEN_WRITE_SETTINGS
#include "SettingsCommand.h"
#include <LabProtocols.h>
#endif
#endif

namespace {
#ifndef ARDUINO
constexpr char host[] = "ridenlink";
#endif
#ifdef ARDUINO
uint32_t readDrops = 0, maxReadSendMs = 0, slowHttp = 0;
class ReadServer : public ESP8266WebServer {
 public:
  ReadServer() : ESP8266WebServer(80) {}
  bool part(const String& body, uint32_t start) {
    const bool ok = writeReadPart(client(),body.c_str(),body.length(),start,
                                  [](){return millis();}, [](){yield();});
    uint32_t elapsedMs = millis() - start;
    if (elapsedMs > maxReadSendMs) maxReadSendMs = elapsedMs;
    if (!ok) {
      ++readDrops;
      client().stop(1);
    }
    return ok;
  }
  bool beginJson(size_t length, uint32_t start) {
    String header;
    _prepareHeader(header,200,"application/json",length);
    return part(header,start);
  }
  bool historyPart(const String& body, uint32_t start) {
    char size[16];
    snprintf(size,sizeof(size),"%x\r\n",unsigned(body.length()));
    return part(size,start) && part(body,start) && part("\r\n",start);
  }
  bool startHistory(uint32_t start) {
    if (!_currentVersion) { send(505,"text/plain","HTTP/1.1 required"); return false; }
    setContentLength(CONTENT_LENGTH_UNKNOWN);
    const bool ok = beginJson(0,start);
    _chunked = false;  // manual chunks below share the same deadline
    return ok;
  }
} server;
#else
ESP8266WebServer server(80);
#endif

void sendReading(const String& body) {
#ifdef ARDUINO
  if (server.method() == HTTP_GET) {
    const uint32_t start = millis();
    if (server.beginJson(body.length(),start)) server.part(body,start);
    return;
  }
#endif
  server.send(200,"application/json",body);
}
#ifdef ARDUINO
riden::Access permissions(server);
#endif
struct HttpGuard {
  uint32_t since = 0;
  bool waiting = false;
  void reset() { waiting = false; }
  // Recover only a listener with queued data and no progress between handlers.
  bool stalled(uint32_t now, bool progress, bool queued) {
    if (progress || !queued) { reset(); return false; }
    if (!waiting) { since = now; waiting = true; }
    if (uint32_t(now - since) < 12000) return false;
    reset();
    return true;
  }
} httpGuard;
bool online = false, connectedBefore = false;
uint32_t reconnects = 0;
#ifdef ARDUINO
uint32_t httpRequests = 0, httpMaxMs = 0, httpRestarts = 0, httpQueued = 0;
#endif

uint32_t minHeap = UINT32_MAX;
uint32_t previousMs = 0;
uint64_t elapsed = 0;
#if RIDEN_SIM || RIDEN_BAUD
riden::Telemetry telemetry;
riden::PollStartup pollStartup;
uint32_t lastSequence = 0, lastFailures = 0;
void sample() {
  if (lastFailures != poller.failures) {
    lastFailures = poller.failures;
    telemetry.interrupt();
#ifdef LIVE_CONTROL
    device::controller->observe({});
#endif
  }
  if (!poller.hasSnapshot()) return;
  const bool fast = poller.sequence() != lastSequence;
#ifdef LIVE_CONTROL
  static uint32_t settings = 0, slow = 0;
  if (!fast && settings == poller.group(riden::PollGroup::Settings).sequence &&
      slow == poller.group(riden::PollGroup::Slow).sequence) return;
  settings = poller.group(riden::PollGroup::Settings).sequence;
  slow = poller.group(riden::PollGroup::Slow).sequence;
#else
  if (!fast) return;
#endif
  lastSequence = poller.sequence();
  const auto& s = poller.snapshot();
#ifdef LIVE_CONTROL
  if (poller.controlFresh(millis()))
    device::controller->observe(device::convert(s,poller.snapshotTimeMs()));
  else device::controller->observe({});
  if (!fast) return;
#endif
  telemetry.record(poller.snapshotTimeMs(), s.outputVoltageMv, s.outputCurrentMa,
                   s.outputPowerMw, s.outputEnabled, s.constantCurrent);
}
#endif

void noStore() {
  // A second client or the 2 s polling interval can retire an idle socket.
  // Advertise a one-response connection before sending any headers.
  server.keepAlive(false);
  server.sendHeader("Cache-Control", "no-store");
}

void history() {
  noStore();
#if RIDEN_SIM || RIDEN_BAUD
#ifdef ARDUINO
  const uint32_t start = millis();
  if (!server.startHistory(start)) return;
  auto writeChunk = [&](const String& s) { return server.historyPart(s,start); };
#else
  auto writeChunk = [&](const std::string& s) { server.sendContent(s); return true; };
  if (!server.chunkedResponseModeStart(200, "application/json")) {
    server.send(505, "text/plain", "HTTP/1.1 required");
    return;
  }
#endif
  if (!writeChunk("{\"source\":\"" DATA_SOURCE "\",\"samples\":[")) return;
  const uint32_t now = millis();
  String chunk;
  chunk.reserve(640);
  for (size_t i = 0; i < telemetry.historySize(); ++i) {
    const auto& s = telemetry.historyAt(i);
    if (i) chunk += ',';
    chunk += F("{\"age_ms\":"); chunk += uint32_t(now - s.timeMs);
    chunk += F(",\"voltage_v\":"); chunk += String(s.mv/1000.0,3);
    chunk += F(",\"current_a\":"); chunk += String(s.ma/1000.0,3);
    chunk += F(",\"power_w\":"); chunk += String(s.mw/1000.0,3);
    chunk += '}';
    if (chunk.length() > 480) {
      if (!writeChunk(chunk)) return;
      chunk.clear();
      yield();
    }
  }
  chunk += F("]}");
  if (!writeChunk(chunk)) return;
#ifdef ARDUINO
  server.part("0\r\n\r\n",start);
#else
  server.chunkedResponseFinalize();
#endif
#else
  server.send(200, "application/json", "{\"source\":\"disabled\",\"samples\":[]}");
#endif
}

#include "MemoryRoutes.h"
#ifdef ARDUINO
#include "Maintenance.h"
#ifdef RIDEN_WRITE_SETTINGS
#include "MemoryEdit.h"
#include "PanelSettings.h"
#include "LabConfig.h"
#include "LabListeners.h"
#endif
#endif

void capabilities() {
  noStore();
#ifdef RIDEN_WRITE_TEST
  if (!labPassed) {
    server.send(500, "application/json", "{\"error\":\"control_lab_failed\"}");
    return;
  }
#endif
  String caps; caps = F("{\"version\":\"" RIDEN_VERSION "\",\"source\":\"" DATA_SOURCE "\","
    "\"memory\":false,\"history_capacity\":60,\"statistics\":true,"
    "\"diagnostics\":true,\"memory_read\":");
#if RIDEN_SIM || RIDEN_BAUD
  caps += canReadMemory() ? "true" : "false";
#else
  caps += "false";
#endif
#ifdef LIVE_CONTROL
  const auto who = permissions.identity();
#ifdef RIDEN_WRITE_SETTINGS
  const bool edit = who.canWrite() && memoryEditAllowed();
  caps += F(",\"memory_write\":"); caps += edit ? "true" : "false";
  caps += F(",\"protection_write\":"); caps += edit ? "true" : "false";
#if RIDEN_EXPERIMENTAL_PANEL_WRITE
  caps += F(",\"panel_write\":"); caps += edit && who.kind == riden::AccessKind::Admin ? "true" : "false";
#else
  caps += F(",\"panel_write\":false");
#endif
#else
  caps += F(",\"memory_write\":false");
#endif
  const bool write = who.canWrite() && device::valid();
  caps += F(",\"read_only\":"); caps += write ? "false" : "true";
  caps += F(",\"setpoint\":"); caps += write && device::settingAllowed() ? "true" : "false";
  caps += F(",\"output\":"); caps += write && device::canOutput ? "true" : "false";
  caps += F(",\"enable\":"); caps += write && device::settingAllowed() && device::canOutput ? "true}" : "false}";
#else
  caps += F(",\"memory_write\":false");
#ifdef RIDEN_WRITE_TEST
  caps += F(",\"control_lab_passed\":true");
#endif
  caps += F(",\"control_lock\":\"read_only_build\",\"read_only\":true,\"setpoint\":false,\"output\":false}");
#endif
  sendReading(caps);
}

#ifndef LIVE_CONTROL
void denyControl() {
  noStore();
#ifdef ARDUINO
  if (!permissions.requireWrite()) return;
#endif
  server.send(403, "application/json", "{\"error\":\"control_disabled\"}");
}

#endif
void statistics() {
  noStore();
#if RIDEN_SIM || RIDEN_BAUD
  sendReading(statisticsJson(DATA_SOURCE, telemetry.stats()));
#else
  server.send(200, "application/json", statisticsJson("disabled", {}));
#endif
}

enum class View { Status, System, Measurement, Protection };

void status(View view) {
  const bool systemInfo = view == View::System;
  noStore();
  String result;
  bool panel = false;
#ifdef ARDUINO
  panel = view == View::Status && server.method() == HTTP_GET && server.arg("panel") == "1";
#endif
  result.reserve(systemInfo || panel ? 1536 : 896);
  result = F("{\"version\":\"" RIDEN_VERSION "\"");
  if (systemInfo || view == View::Status) {
    result += F(",\"uptime_s\":");
    result += uint32_t(elapsed/1000);
    const uint32_t currentHeap = ESP.getFreeHeap();
    if (currentHeap < minHeap) minHeap = currentHeap;
    result += F(",\"heap_free\":"); result += currentHeap;
    result += F(",\"heap_min\":"); result += minHeap;
    result += F(",\"rssi_dbm\":"); result += WiFi.RSSI();
    result += F(",\"ota_ready\":"); result += (riden::otaReady() ? "true" : "false");
    result += F(",\"ota_space\":"); result += ESP.getFreeSketchSpace();
  }
#if RIDEN_SIM || RIDEN_BAUD
  result += F(",\"source\":\"" DATA_SOURCE "\"");
  result += F(",\"poll_error\":"); result += static_cast<unsigned>(poller.lastError());
  result += F(",\"exception\":"); result += poller.exceptionCode();
  result += F(",\"sequence\":"); result += poller.sequence();
  result += F(",\"failures\":"); result += poller.failures;
  if (poller.failures) {
    result += F(",\"last_failed_register\":"); result += poller.failedRegister;
  }
  result += F(",\"model_raw\":"); result += poller.detectedModel;
  result += F(",\"firmware_raw\":"); result += poller.detectedFirmware;
  result += F(",\"protocol_raw\":"); result += poller.detectedProtocol;
  if (systemInfo || view == View::Status) {
    result += F(",\"poll_hz\":"); result += poller.splitRatesActive() ? 5 : 1;
  }
  if (systemInfo) {
    appendDiagnostics(result, poller.diagnostics());
    const uint32_t now = millis();
    const uint32_t timeouts = poller.diagnostics().errorCounts[static_cast<size_t>(riden::Error::Timeout)];
    auto groupInfo = [&](const char* name, riden::PollGroup id) {
      const auto& g = poller.group(id);
      result += F(",\""); result += name; result += F("_age_ms\":");
      if (g.sequence) result += uint32_t(now - g.timeMs); else result += "null";
      result += F(",\""); result += name; result += F("_valid\":");
      result += poller.groupFresh(id,now) ? "true" : "false";
      result += F(",\""); result += name; result += F("_sequence\":"); result += g.sequence;
      result += F(",\""); result += name; result += F("_failures\":"); result += g.failedCycles;
    };
    groupInfo("fast",riden::PollGroup::Fast);
    groupInfo("settings",riden::PollGroup::Settings);
    groupInfo("slow",riden::PollGroup::Slow);
    result += F(",\"uart_timeouts\":"); result += timeouts;
  }
  if (poller.hasSnapshot()) {
    const auto& s = poller.snapshot();
    const uint32_t age = millis() - poller.snapshotTimeMs();
    result += F(",\"valid\":"); result += (age < 3000 && poller.controlFresh(millis()) && poller.lastError()==riden::Error::None ? "true" : "false");
    result += F(",\"age_ms\":"); result += age;
    if (view == View::Protection) {
      result += F(",\"protection\":"); result += s.protectionState;
      result += F(",\"limits\":");
      appendLimits(result, s);
    } else {
      result += F(",\"measurement\":{\"voltage_v\":"); result += String(s.outputVoltageMv/1000.0,3);
      result += F(",\"current_a\":"); result += String(s.outputCurrentMa/1000.0,3);
      result += F(",\"power_w\":"); result += String(s.outputPowerMw/1000.0,3);
      result += F(",\"set_voltage_v\":"); result += String(s.setVoltageMv/1000.0,3);
      result += F(",\"set_current_a\":"); result += String(s.setCurrentMa/1000.0,3);
      result += F(",\"input_v\":"); result += String(s.inputVoltageMv/1000.0,3);
      result += F(",\"temperature_c\":"); result += s.temperatureC;
      result += F(",\"external_temperature_c\":");
      if (s.externalTemperatureRead && s.externalTemperatureInRange) result += s.externalTemperatureC;
      else result += F("null");
      result += F(",\"mode\":"); result += (s.constantCurrent ? "\"CC\"" : "\"CV\"");
      result += F(",\"output\":"); result += (s.outputEnabled ? "true" : "false");
      result += F(",\"protection\":"); result += s.protectionState;
      result += '}';
    }
  } else
#else
  result += F(",\"source\":\"disabled\"");
#endif
  {
    result += F(",\"valid\":false,\"age_ms\":null");
    if (view == View::Protection) result += F(",\"protection\":null,\"limits\":null");
    else result += F(",\"measurement\":null");
  }
  if (systemInfo) {
    result += F(",\"reset_reason\":\""); result += ESP.getResetReason();
    result += F("\",\"heap_fragmentation_pct\":"); result += ESP.getHeapFragmentation();
    result += F(",\"heap_max_block\":"); result += ESP.getMaxFreeBlockSize();
    result += F(",\"wifi_reconnects\":"); result += reconnects;
    result += F(",\"uart_baud\":"); result += RIDEN_BAUD;
    result += F(",\"unit\":"); result += RIDEN_UNIT;
#if RIDEN_SIM || RIDEN_BAUD
    result += F(",\"poll_start_ms\":"); result += pollStartup.startedMs;
    result += F(",\"poll_start_max_gap_ms\":"); result += pollStartup.maxGapMs;
#endif
#ifdef ARDUINO
    result += F(",\"boot_id\":\""); result += bootId;
    result += F("\",\"hostname\":\""); result += networkHostname();
    result += F("\",\"ip\":\""); result += WiFi.localIP().toString();
    result += F("\",\"mac\":\""); result += WiFi.macAddress();
    result += F("\",\"installation_saved\":"); result += riden::installationSaved() ? "true" : "false";
    result += F(",\"heap_largest\":"); result += ESP.getMaxFreeBlockSize();
    result += F(",\"heap_fragmentation\":"); result += ESP.getHeapFragmentation();
    result += F(",\"http_queued\":"); result += httpQueued;
    result += F(",\"http_read_drops\":"); result += readDrops;
    result += F(",\"http_send_max_ms\":"); result += maxReadSendMs;
    result += F(",\"http_slow\":"); result += slowHttp;
    result += F(",\"http_requests\":"); result += httpRequests;
    result += F(",\"http_max_ms\":"); result += httpMaxMs;
    result += F(",\"login_slice_max_ms\":"); result += permissions.maxLoginSliceMs();
    result += F(",\"http_restarts\":"); result += httpRestarts;
#endif
  }
#ifdef LIVE_CONTROL
  if (view==View::Status) device::append(result,permissions);
#endif
#ifdef ARDUINO
  if (panel) {
    DynamicJsonDocument doc(512);
    permissions.describeSession(doc);
    if (doc.overflowed()) {
      server.send(503, "application/json", "{\"error\":\"session_unavailable\"}");
      return;
    }
    result += F(",\"session\":");
    serializeJson(doc, result);
  }
#endif
  result += '}';
  sendReading(result);
}
}

void setup() {
#ifdef RIDEN_WRITE_TEST
  labPassed = lab::run();
#endif
#if RIDEN_BENCH
  Serial.begin(115200);
#elif RIDEN_BAUD
  Serial.begin(RIDEN_BAUD, SERIAL_8N1);
#endif
#ifdef ARDUINO
  riden::loadInstallation();
#endif
  networkBegin();
#ifdef ARDUINO
  riden::clockBegin();
  permissions.setHostname(networkHostname());
  permissions.begin(RIDEN_ADMIN_PASSWORD);
  server.addHook([](const String&, const String&, WiFiClient*, ESP8266WebServer::ContentTypeFunction) {
    ++httpRequests;
    return ESP8266WebServer::CLIENT_REQUEST_CAN_CONTINUE;
  });
#endif
#ifdef LIVE_CONTROL
  device::begin();
#endif
#ifdef ARDUINO
  riden::otaBegin(networkHostname());
  maintenanceRoutes();
#ifdef RIDEN_WRITE_SETTINGS
  memoryEditRoutes();
  panelSettingsRoutes();
  labConfigBegin();
  labConfigRoutes();
#endif
#else
  riden::otaBegin(host);
#endif
  server.on("/", HTTP_GET, []() {
    noStore();
    server.sendHeader("X-Frame-Options","DENY");
    server.sendHeader("Content-Encoding","gzip");
    server.send_P(200, PSTR("text/html; charset=utf-8"), reinterpret_cast<PGM_P>(page), sizeof(page));
  });
  server.on("/api/v1/status", HTTP_GET, [](){ status(View::Status); });
  server.on("/api/v1/system", HTTP_GET, [](){ status(View::System); });
  server.on("/api/v1/measurement", HTTP_GET, [](){ status(View::Measurement); });
  server.on("/api/v1/protection", HTTP_GET, [](){ status(View::Protection); });
  server.on("/api/v1/statistics", HTTP_GET, statistics);
  server.on("/api/v1/history", HTTP_GET, history);
  memoryRoutes();
  server.on("/api/v1/capabilities", HTTP_GET, capabilities);
#ifdef LIVE_CONTROL
  server.on("/api/v1/audit", HTTP_GET, [](){ noStore(); device::audit(server,permissions); });
  for (bool setpoint : {true,false}) {
    server.on(setpoint ? "/api/v1/setpoint" : "/api/v1/output", HTTP_PUT, [setpoint](){
      noStore();
      if (!memoryReader.readyForHandoff()) {
        server.send(503, "application/json", "{\"error\":\"uart_busy\"}");
        return;
      }
      if (device::command(server,permissions,setpoint)) {
        sample();
        status(View::Status);
      } else sample();
    });
  }
#else
  server.on("/api/v1/setpoint", HTTP_PUT, denyControl);
  server.on("/api/v1/output", HTTP_PUT, denyControl);
#endif
  server.onNotFound([](){noStore();server.send(404,"text/plain","Not found");});
}

void loop() {
  const uint32_t now = millis();
  elapsed += uint32_t(now - previousMs);
  previousMs = now;
  const uint32_t freeHeap = ESP.getFreeHeap();
  if (freeHeap < minHeap) minHeap = freeHeap;
  networkHandle();
#ifdef ARDUINO
  riden::clockTick();
#ifdef RIDEN_WRITE_SETTINGS
  serviceLab();
#endif
  riden::webOtaHandle();
  if (restartQueued && int32_t(millis()-restartAt) >= 0) ESP.restart();
  // Keep the accepted response's TCP connection alive during the Wi-Fi grace
  // period, without accepting any subsequent request or handing over UART.
  if (networkChangeQueued()) {
    yield();
    return;
  }
  if (restartQueued || networkSetupActive() || networkTestActive()) {
    if (online) {
      permissions.serviceLogin(false);
      server.stop();
      online = false;
    }
    yield();
    return;
  }
#if RIDEN_BAUD && !RIDEN_FIXTURE
  if (poller.readyForHandoff(millis()) && memoryReader.readyForHandoff())
#endif
#endif
  riden::otaHandle();
#if RIDEN_SIM || RIDEN_BAUD
  // A failed memory read owns RX until late bytes have been drained.
  if (!memoryReader.readyForHandoff()) memoryReader.recover();
#endif
  if (WiFi.status() == WL_CONNECTED) {
    if (!online) {
      server.begin();
      if (connectedBefore) ++reconnects;
      connectedBefore = online = true;
#if RIDEN_BENCH
      Serial.printf("RidenLink %s IP %s\n", RIDEN_VERSION, WiFi.localIP().toString().c_str());
#endif
    }
#if RIDEN_SIM || RIDEN_BAUD
    // Do not service a long HTTP handler or hand over UART in the middle of a frame.
    if (poller.readyForHandoff(millis()) && !riden::otaBusy())
#endif
    {
#ifdef ARDUINO
      const uint32_t started = millis(), before = httpRequests;
      permissions.serviceLogin(true);
#endif
      server.handleClient();
#ifdef ARDUINO
      riden::webOtaHandle();
      const uint32_t duration = millis() - started;
      if (duration >= 500) ++slowHttp;
      if (duration > httpMaxMs) httpMaxMs = duration;
      const bool queued = server.getServer().hasClientData();
      if (queued && before != httpRequests) ++httpQueued;
      if (httpGuard.stalled(millis(), before != httpRequests, queued)) {
        server.client().stop(50);
        server.begin();
        ++httpRestarts;
      }
#endif
    }
  } else {
#ifdef ARDUINO
    permissions.serviceLogin(false);
#endif
    if (online) {
      httpGuard.reset();
      server.stop();
      online = false;
    }
  }
#if RIDEN_SIM || RIDEN_BAUD
  if (memoryReader.readyForHandoff() && pollStartup.ready(elapsed + uint32_t(millis() - now)))
    poller.tick(millis());
  sample();
#endif
  yield();
}
