#pragma once
// Included once inside main.cpp, in the same scope as server, transport and poller.
#if RIDEN_SIM || RIDEN_BAUD
riden::MemoryReader memoryReader(transport, []()->uint32_t { return millis(); }, [](){ yield(); }, RIDEN_UNIT);
bool canReadMemory() {
  return poller.controlFresh(millis()) && poller.lastError() == riden::Error::None &&
         millis() - poller.snapshotTimeMs() < 3000 && riden::supportsMemories(poller.snapshot());
}
#endif

void memories(int selected) {
  noStore();
#if RIDEN_SIM || RIDEN_BAUD
  if (!canReadMemory() || !poller.readyForHandoff(millis()) || !memoryReader.readyForHandoff()) {
    server.send(503, "application/json", "{\"error\":\"memory_unavailable\"}");
    return;
  }
  riden::MemoryBank bank{};
  if (memoryReader.read(poller.snapshot(), bank) != riden::Error::None) {
    server.send(502, "application/json", "{\"error\":\"memory_read_failed\"}");
    return;
  }
  String result;
  result.reserve(selected < 0 ? 1500 : 210);
  result = F("{\"source\":\"" DATA_SOURCE "\",\"valid\":true,");
  result += selected < 0 ? "\"memories\":[" : "\"memory\":";
  for (size_t i = 0; i < riden::MemorySlotCount; ++i) {
    if (selected >= 0 && size_t(selected) != i) continue;
    if (selected < 0 && i) result += ',';
    const auto& item = bank.slots[i];
    result += F("{\"id\":"); result += unsigned(i);
    result += F(",\"voltage_mv\":"); result += item.voltageMv;
    result += F(",\"current_ma\":"); result += item.currentMa;
    result += F(",\"ovp_mv\":"); result += item.ovpMv;
    result += F(",\"ocp_ma\":"); result += item.ocpMa;
    result += F(",\"opp_mw\":"); result += item.oppMw;
    result += '}';
  }
  if (selected < 0) result += ']';
  result += '}';
  server.send(200, "application/json", result);
#else
  (void)selected;
  server.send(503, "application/json", "{\"error\":\"memory_unavailable\"}");
#endif
}

void memoryRoutes() {
  server.on("/api/v1/memories", HTTP_GET, [](){ memories(-1); });
  // Only literal routes. No caller-supplied register, count or Modbus function.
  static const char* const paths[] = {
    "/api/v1/memories/0", "/api/v1/memories/1", "/api/v1/memories/2", "/api/v1/memories/3",
    "/api/v1/memories/4", "/api/v1/memories/5", "/api/v1/memories/6", "/api/v1/memories/7",
    "/api/v1/memories/8", "/api/v1/memories/9"
  };
  for (int i = 0; i < 10; ++i) server.on(paths[i], HTTP_GET, [i](){ memories(i); });
}
