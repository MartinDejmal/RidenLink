#include "RidenMemories.h"
#include <assert.h>
#include <string.h>

using namespace riden;
namespace {
uint32_t ms;
uint32_t now() { return ms; }
void wait() { ++ms; }

class Device : public Transport {
public:
    uint16_t words[980]{};
    unsigned writes = 0, loseAt = 0;
    bool silentAfterSave = false;
    uint16_t savedBrightness = 2;
    Device() {
        words[0] = 60062; words[1] = 1; words[3] = 142;
        words[512] = 0x1234; words[513] = 8; words[515] = 0x7001;
        words[516] = 500; words[517] = 1000; words[518] = 4800;
        words[527] = 25; words[528] = 25;
        for (size_t slot = 0; slot < 10; ++slot) {
            uint16_t* w = words + 920 + 6 * slot;
            w[0] = 500; w[1] = 1000; w[2] = 6200; w[3] = 6200;
        }
        words[538] = 6200; words[539] = 6200;
        words[48] = 2026; words[49] = 12; words[50] = 22;
        words[590] = 0; words[660] = 1; words[661] = 3;
    }
    bool send(const uint8_t* bytes, size_t size) override {
        assert(size == 8);
        const uint16_t first = uint16_t(bytes[2] << 8) | bytes[3];
        const uint16_t value = uint16_t(bytes[4] << 8) | bytes[5];
        offset = 0;
        if (bytes[1] == 6) {
            assert(allowedWriteRequest(bytes, size));
            assert(words[525] == 0);
            ++writes;
            words[first] = value;
            if (first == 889 && value == 0x5A11) savedBrightness = words[661];
            if (first >= 922 && first <= 925) words[538 + first - 922] = value;
            if (writes == loseAt) { length = 0; return true; }
            memcpy(frame, bytes, 8);
            length = 8;
            return true;
        }
        assert(bytes[1] == 3 && allowedRead(first, value));
        if (silentAfterSave && words[889] == 0x5A11) { length = 0; return true; }
        length = 5 + 2 * value;
        frame[0] = 1; frame[1] = 3; frame[2] = uint8_t(2 * value);
        for (uint16_t i = 0; i < value; ++i) {
            frame[3+2*i] = uint8_t(words[first+i] >> 8);
            frame[4+2*i] = uint8_t(words[first+i]);
        }
        const uint16_t crc = crc16(frame, length-2);
        frame[length-2] = uint8_t(crc); frame[length-1] = uint8_t(crc >> 8);
        return true;
    }
    int receive() override { return offset < length ? frame[offset++] : -1; }
private:
    uint8_t frame[125]{};
    size_t length = 0, offset = 0;
};
}
// Model the two FC06 commands separately. Losing an ACK after the display
// group was persisted is different from losing it after only the RAM edit.
static void disconnectedPanel(unsigned missingAck, bool silentAfterSave) {
    Device device;
    device.words[661] = 2;
    device.loseAt = missingAck;
    device.silentAfterSave = silentAfterSave;
    MemoryReader reader(device, now, wait);
    WriteSession session(device, now, wait);
    Snapshot identity{};
    PanelSettings previous{};
    assert(session.read(identity));
    assert(reader.readPanelSettings(identity, previous) == Error::None);
    PanelSettings desired = previous;
    desired.brightness = 3;
    const uint32_t start = ms;
    assert(reader.writePanelSettings(identity, previous, desired) == WriteOutcome::Unknown);
    assert(ms - start < 2000 && reader.readyForHandoff());
    const unsigned writes = missingAck == 1 ? 1u : 2u;
    assert(device.writes == writes && device.words[661] == 3);
    device.silentAfterSave = false;
    device.words[661] = device.savedBrightness;
    PanelSettings restored{};
    assert(session.read(identity) && !identity.outputEnabled);
    assert(reader.readPanelSettings(identity, restored) == Error::None);
    assert(restored.brightness == (missingAck == 1 ? 2 : 3));
    assert(device.writes == writes);
}

int main() {
    disconnectedPanel(1, false);
    disconnectedPanel(2, false);
    disconnectedPanel(0, true);
    Device device;
    MemoryReader reader(device, now, wait);
    WriteSession session(device, now, wait);
    Snapshot identity{};
    assert(session.read(identity));
    PanelSettings current{};
    assert(reader.readPanelSettings(identity, current) == Error::None);
    PanelSettings desired = current;
    desired.brightness = 5;
    assert(reader.writePanelSettings(identity, current, desired) == WriteOutcome::Acknowledged);
    assert(device.words[661] == 5 && device.words[889] == 0x5A11);
    assert(reader.writePanelSettings(identity, current, desired) == WriteOutcome::Rejected);
    assert(device.writes == 2);
    current = desired; desired.language = 2; desired.muted = true;
    assert(reader.writePanelSettings(identity, current, desired) == WriteOutcome::Rejected);
    assert(device.writes == 2);
    assert(reader.writePanelClock(identity, {2028,2,29,12,34,56}) == WriteOutcome::Acknowledged);
    assert(device.words[48] == 2028 && device.words[50] == 29);
    MemoryBank bank{};
    assert(reader.read(identity, bank) == Error::None);
    MemorySlot next = bank.slots[1]; next.currentMa = 6100; next.voltageMv = 5000;
    assert(reader.writeMemory(identity, 1, bank.slots[1], next) == WriteOutcome::Acknowledged);
    assert(device.words[927] == 6100);
    assert(reader.writeMemory(identity, 1, bank.slots[1], next) == WriteOutcome::Rejected);
    assert(reader.writeProtections(identity, 60000, 6100, 100000) == WriteOutcome::Acknowledged);
    assert(device.words[538] == 6000 && device.words[539] == 6100 && device.words[541] == 10000);
    assert(session.read(identity));
    assert(reader.read(identity, bank) == Error::None);
    next = bank.slots[1]; next.currentMa = 1000; next.voltageMv = 10000;
    device.loseAt = device.writes + 1;
    assert(reader.writeMemory(identity, 1, bank.slots[1], next) == WriteOutcome::Unknown);
    assert(device.writes == device.loseAt && reader.readyForHandoff());
    assert(device.words[926] == 500 && device.words[927] == 1000);
    device.words[525] = 0x100;
    const unsigned before = device.writes;
    assert(reader.writePanelClock(identity, {2026,1,1,0,0,0}) == WriteOutcome::Rejected);
    assert(device.writes == before);
}
