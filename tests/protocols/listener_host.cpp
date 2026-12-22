// Exercise the actual ESP listener loop with in-memory TCP clients.
#include <cassert>
#include <cstring>
#include <memory>
#include <string>
#include <LabProtocols.h>

struct Wire {
    bool open = true;
    int space = 512, ip = 1;
    std::string in, out;
};
struct WiFiClient {
    std::shared_ptr<Wire> wire;
    void stop(unsigned) { if (wire) wire->open = false; }
    int remoteIP() { return wire->ip; }
    bool connected() { return wire && wire->open; }
    void setNoDelay(bool) {}
    void setTimeout(int) {}
    int available() { return wire->in.size(); }
    int read() {
        int b = uint8_t(wire->in.front());
        wire->in.erase(0,1);
        return b;
    }
    int availableForWrite() { return wire->space; }
    size_t write(const uint8_t* bytes,size_t size) {
        wire->out.append(reinterpret_cast<const char*>(bytes),size);
        return size;
    }
};
struct WiFiServer {
    bool up = false;
    WiFiClient next;
    explicit WiFiServer(int) {}
    void begin(int,int) { up = true; }
    void stop() { up = false; }
    int status() { return up; }
    bool hasClient() { return next.connected(); }
    WiFiClient accept() { auto result = next; next = {}; return result; }
    std::shared_ptr<Wire> connect() { return next.wire = std::make_shared<Wire>(); }
};
struct FakePoller {
    bool valid = true;
    bool controlFresh(uint32_t) { return valid; }
    riden::Snapshot snapshot() { riden::Snapshot s{}; s.model = 60062; s.protocolVersion = 8; s.serial = 1; s.outputVoltageMv = 5000; return s; }
} poller;
struct JsonDocument { unsigned field; unsigned& operator[](const char*) { return field; } };
bool online = true, restartQueued = false, enabled = false;
const int WL_CONNECTED = 1;
struct WiFiStatus { int status() { return 1; } } WiFi;
bool networkChangeQueued() { return false; }
bool networkTestActive() { return false; }
bool networkSetupActive() { return false; }
const char* networkState() { return "configured"; }
namespace riden {
bool otaBusy() { return false; }
bool installationSaved() { return true; }
}
bool labScpiEnabled() { return enabled; }
bool labModbusEnabled() { return enabled; }
uint32_t t = 0;
uint32_t millis() { return t; }
#define RIDEN_VERSION "0.9.0-rc1"
#include "LabListeners.h"

int main() {
    serviceLab();
    assert(!scpiPort.listening && !modbusPort.listening);
    enabled = true;
    serviceLab();
    assert(scpiPort.listening && modbusPort.listening);
    auto a = scpiPort.listener.connect();
    auto b = modbusPort.listener.connect();
    a->in = "MEAS:VO";
    b->in = std::string("\0\1\0\0\0\6\1\6\0\22\0\1",12);
    serviceLab();
    assert(a->out.empty() && b->out.size()==9 && uint8_t(b->out[7])==0x86);
    auto extra = scpiPort.listener.connect();
    a->in = "LT?\nMEAS:VOLT?\n";
    serviceLab();
    assert(!extra->open && a->open && scpiPort.queries==1 && std::stod(a->out)==5);
    assert(scpiPort.faults.busySame == 1 && modbusPort.faults.invalid == 1);
    auto other = scpiPort.listener.connect();
    other->ip = 2;
    poller.valid = false;
    serviceLab();
    assert(scpiPort.queries==2 && a->out.find("NAN")!=std::string::npos);
    a->in = "MEAS:";
    t = UINT32_MAX-10;
    scpiPort.lastByte = modbusPort.lastByte = t;
    serviceLab();
    t += 3001;
    serviceLab();
    assert(!a->open && b->open);
    assert(!other->open && scpiPort.faults.busyOther == 1);
    assert(scpiPort.faults.stale == 1 && scpiPort.faults.timeout == 1);
    poller.valid = true;
    auto c = scpiPort.listener.connect();
    c->in = "*IDN?\n";
    c->space = 0;
    serviceLab();
    assert(!c->open);
    assert(scpiPort.faults.send == 1 && scpiPort.faults.total() == 5);
    auto partial = scpiPort.listener.connect();
    partial->in = "V";
    serviceLab();
    partial->open = false;
    serviceLab();
    assert(scpiPort.faults.incomplete == 1 && scpiPort.accepted == 3);
    t += 60001;
    serviceLab();
    assert(!b->open);
    auto d = scpiPort.listener.connect();
    serviceLab();
    restartQueued = true;
    serviceLab();
    assert(!d->open && !scpiPort.listening && !modbusPort.listening);
}
