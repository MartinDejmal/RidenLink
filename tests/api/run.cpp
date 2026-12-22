#include "main.cpp"
#include <cassert>
struct Sink {
  bool open = true, partial = false;
  int space = 3;
  unsigned sent = 0;
  bool connected() { return open; }
  int availableForWrite() { return space; }
  void setTimeout(unsigned t) { assert(t && t <= 40); }
  size_t write(const uint8_t*,size_t n) {
    assert(n <= unsigned(space));
    if (partial) --n;
    sent += n;
    return n;
  }
};
static void testBudget() {
  Sink sink;
  uint32_t start = UINT32_MAX-10, now = start;
  auto send = [&]() {
    return writeReadPart(sink,"abcdef",6,start,[&](){return now;},[&](){++now;});
  };
  assert(send() && sink.sent == 6);
  sink.partial = true;
  assert(!send() && sink.sent == 8);
  sink.space = 0;
  now += 340;
  assert(!send() && now - start == 350 && sink.sent == 8);
  sink.space = 3;
  assert(!send() && sink.sent == 8);
  start = now;
  sink.open = false;
  assert(!send() && now == start);
}
int main() {
  testBudget();
  HttpGuard guard;
  assert(!guard.stalled(0, false, false));
  assert(!guard.stalled(10, false, true));
  assert(!guard.stalled(12009, false, true));
  assert(guard.stalled(12010, false, true));
  assert(!guard.stalled(13000, false, true));
  assert(!guard.stalled(26000, true, true));
  assert(!guard.stalled(30000, false, true));
  assert(!guard.stalled(45000, false, false));
  assert(!guard.stalled(UINT32_MAX-1000, false, true));
  assert(guard.stalled(11000, false, true));
  setup();
  assert(server.routes.size() == 21);
  server.routes.at("/")();
  // Reads are public. The host fixture has no physical command path.
  server.routes.at("/api/v1/capabilities")();
  for (auto path : {"setpoint", "output"}) {
    server.routes.at(std::string("/api/v1/") + path)();
    assert(server.code == 403);
  }
  server.routes.at("/api/v1/statistics")();
  for (; clockMs < 10000; ++clockMs) loop();
  assert(server.starts == 1 && server.handled > 0);
  const auto handled = server.handled;
  WiFi.connected = false;
  for (; clockMs < 50000; ++clockMs) loop();
  assert(server.stops == 1 && server.handled == handled);
  WiFi.connected = true;
  for (; clockMs < 75000; ++clockMs) loop();
  assert(server.starts == 2 && server.stops == 1 && server.handled > handled);
  for (auto path : {"status", "measurement", "protection", "statistics", "system", "history"})
    server.routes.at(std::string("/api/v1/") + path)();
  while (!poller.readyForHandoff(clockMs)) { loop(); ++clockMs; }
  server.routes.at("/api/v1/capabilities")();
  server.routes.at("/api/v1/memories")();
  assert(server.code == 200);
  server.routes.at("/api/v1/memories/9")();
  assert(server.code == 200);
  assert(!server.routes.count("/api/v1/memories/10"));
  clockMs += 3000;
  server.routes.at("/api/v1/memories")();
  assert(server.code == 503);
  server.routes.at("/api/v1/status")();
}
