#include "RidenMemories.h"
#include "RidenSimulator.h"

#include <assert.h>

using namespace riden;

namespace {
uint32_t clockMs = 0;
uint32_t now() { return clockMs; }
void wait() { ++clockMs; }

enum class Fault { None, Corrupt, Timeout, Late, Extra, Truncated, Exception, Overflow, Noise };

class Fixture : public Transport {
public:
    bool send(const uint8_t* bytes, size_t size) override {
        ++requests;
        assert(size == 8 && bytes[0] == 1 && bytes[1] == 3);
        assert(bytes[2] == 3 && bytes[3] == 152 && bytes[4] == 0 && bytes[5] == 60);
        assert(simulator.send(bytes, size));
        length = offset = 0;
        for (int b = simulator.receive(); b >= 0; b = simulator.receive())
            frame[length++] = static_cast<uint8_t>(b);
        assert(length == 125);
        availableAt = clockMs;
        switch (fault) {
        case Fault::Corrupt: frame[length - 1] ^= 1; break;
        case Fault::Timeout: length = 0; break;
        case Fault::Late: availableAt += 260; break;
        case Fault::Extra: frame[length++] = 0; break;
        case Fault::Truncated: --length; break;
        case Fault::Exception: frame[1] = 0x83; frame[2] = 2; length = 5; updateCrc(); break;
        case Fault::Overflow:
            frame[11] = frame[12] = frame[13] = frame[14] = 255;
            updateCrc();
            break;
        case Fault::Noise: noise = true; break;
        case Fault::None: break;
        }
        return true;
    }

    int receive() override {
        if (noise) return 0;
        if (uint32_t(clockMs - availableAt) >= 0x80000000u) return -1;
        return offset < length ? frame[offset++] : -1;
    }

    Fault fault = Fault::None;
    unsigned requests = 0;
    bool noise = false;

private:
    void updateCrc() {
        const uint16_t crc = crc16(frame, length - 2);
        frame[length - 2] = static_cast<uint8_t>(crc);
        frame[length - 1] = static_cast<uint8_t>(crc >> 8);
    }

    SimulatorTransport simulator;
    uint8_t frame[126]{};
    size_t length = 0, offset = 0;
    uint32_t availableAt = 0;
};

class PanelFixture : public Transport {
public:
    bool send(const uint8_t* bytes, size_t size) override {
        ++requests;
        assert(size == 8 && bytes[0] == 1 && bytes[1] == 3);
        assert(bytes[2] == 0 && bytes[3] == 48 && bytes[4] == 0 && bytes[5] == 6);
        assert(crc16(bytes,6) == (uint16_t(bytes[7]) << 8 | bytes[6]));
        frame[0] = 1; frame[1] = 3; frame[2] = 12;
        for (size_t i = 0; i < 6; ++i) {
            frame[3+2*i] = static_cast<uint8_t>(words[i] >> 8);
            frame[4+2*i] = static_cast<uint8_t>(words[i]);
        }
        length = 17;
        if (fault == Fault::Exception) { frame[1] = 0x83; frame[2] = 2; length = 5; }
        const uint16_t crc = crc16(frame, length - 2);
        frame[length-2] = static_cast<uint8_t>(crc);
        frame[length-1] = static_cast<uint8_t>(crc >> 8);
        offset = 0;
        availableAt = clockMs;
        switch (fault) {
        case Fault::Corrupt: frame[length-1] ^= 1; break;
        case Fault::Timeout: length = 0; break;
        case Fault::Late: availableAt += 260; break;
        case Fault::Extra: frame[length++] = 0; break;
        case Fault::Truncated: --length; break;
        case Fault::Noise: noise = true; break;
        default: break;
        }
        return true;
    }
    int receive() override {
        if (noise) return 0;
        if (uint32_t(clockMs - availableAt) >= 0x80000000u) return -1;
        return offset < length ? frame[offset++] : -1;
    }
    uint16_t words[6] = {2024, 2, 29, 23, 59, 59};
    unsigned requests = 0;
    Fault fault = Fault::None;
    bool noise = false;
private:
    uint8_t frame[18]{};
    size_t length = 0, offset = 0;
    uint32_t availableAt = 0;
};

Snapshot identity() {
    Snapshot id{};
    id.model = 60062;
    id.serial = 1;
    id.firmwareVersion = 142;
    id.protocolVersion = 8;
    id.firmwareExtension = 0x7001;
    return id;
}
}

int main() {
    Fixture fixture;
    MemoryReader reader(fixture, now, wait);
    MemoryBank bank{};
    const Snapshot valid = identity();
    Snapshot wrong = valid;
    wrong.protocolVersion = 7;
    assert(!supportsMemories(wrong));
    assert(reader.read(wrong, bank) == Error::UnsupportedDevice);
    assert(fixture.requests == 0);

    assert(allowedRead(920, 60));
    assert(!allowedRead(919, 61));
    assert(!allowedRead(920, 59));
    assert(!allowedRead(920, 61));
    assert(!allowedRead(80, 40));

    clockMs = UINT32_MAX - 10;
    assert(reader.read(valid, bank) == Error::None);
    assert(fixture.requests == 1);
    assert(reader.readyForHandoff());
    assert(bank.slots[0].voltageMv == 12500);
    assert(bank.slots[0].currentMa == 1500);
    assert(bank.slots[0].ovpMv == 14000);
    assert(bank.slots[0].ocpMa == 2000);
    assert(bank.slots[0].oppMw == 22000);
    for (size_t i = 1; i < MemorySlotCount; ++i) {
        assert(bank.slots[i].voltageMv == 3300 + i * 1000);
        assert(bank.slots[i].currentMa == 500 + i * 100);
        assert(bank.slots[i].ovpMv == 4500 + i * 1000);
        assert(bank.slots[i].ocpMa == 750 + i * 100);
        assert(bank.slots[i].oppMw == (i * 1000 + (i == 9 ? 65536 : 0)) * 10);
    }

    struct FaultCase { Fault fault; Error error; };
    const FaultCase cases[] = {
        {Fault::Corrupt, Error::Crc},
        {Fault::Timeout, Error::Timeout},
        {Fault::Late, Error::Timeout},
        {Fault::Extra, Error::Length},
        {Fault::Truncated, Error::Length},
        {Fault::Exception, Error::Exception},
        {Fault::Overflow, Error::InvalidData}
    };
    for (const FaultCase& test : cases) {
        const uint32_t start = clockMs;
        fixture.fault = test.fault;
        bank.slots[0].voltageMv = 123;
        assert(reader.read(valid, bank) == test.error);
        assert(clockMs - start >= 250);
        assert(reader.readyForHandoff());
        assert(bank.slots[0].voltageMv == 123);
        assert(reader.exceptionCode() == (test.fault == Fault::Exception ? 2 : 0));
    }
    fixture.fault = Fault::Noise;
    assert(reader.read(valid, bank) == Error::Length);
    assert(!reader.readyForHandoff());
    assert(!reader.recover());
    fixture.noise = false;
    assert(reader.recover());
    fixture.fault = Fault::None;
    assert(reader.read(valid, bank) == Error::None);
    assert(bank.slots[0].voltageMv == 12500);

    PanelFixture panel;
    MemoryReader readerPanel(panel, now, wait);
    PanelClock clock{};
    assert(allowedRead(48, 6));
    assert(!allowedRead(48, 5) && !allowedRead(48, 7) && !allowedRead(49, 5));
    wrong = valid;
    wrong.firmwareExtension = 0;
    assert(readerPanel.readPanelClock(wrong, clock) == Error::UnsupportedDevice);
    wrong = valid;
    wrong.outputEnabled = true;
    assert(readerPanel.readPanelClock(wrong, clock) == Error::InvalidData);
    wrong.outputEnabled = false;
    wrong.outputPowerMw = 1;
    assert(readerPanel.readPanelClock(wrong, clock) == Error::InvalidData);
    assert(panel.requests == 0);
    clockMs = UINT32_MAX - 10;
    assert(readerPanel.readPanelClock(valid, clock) == Error::None);
    assert(clock.year == 2024 && clock.month == 2 && clock.day == 29 &&
           clock.hour == 23 && clock.minute == 59 && clock.second == 59);
    assert(readerPanel.readyForHandoff());

    const uint16_t invalid[][6] = {
        {1999,2,28,12,30,30}, {2100,2,28,12,30,30}, {2026,0,1,12,30,30},
        {2026,13,1,12,30,30}, {2026,2,29,12,30,30}, {2026,4,31,12,30,30},
        {2026,12,0,12,30,30}, {2026,12,21,24,30,30}, {2026,12,21,12,60,30},
        {2026,12,21,12,30,60}
    };
    for (const auto& words : invalid) {
        for (size_t i = 0; i < 6; ++i) panel.words[i] = words[i];
        assert(readerPanel.readPanelClock(valid, clock) == Error::InvalidData);
        assert(clock.year == 2024 && clock.day == 29);
        assert(readerPanel.readyForHandoff());
    }
    panel.words[5] = 30;
    for (const FaultCase& test : cases) {
        if (test.fault == Fault::Overflow) continue;
        const uint32_t start = clockMs;
        panel.fault = test.fault;
        assert(readerPanel.readPanelClock(valid, clock) == test.error);
        assert(clockMs - start >= 250);
        assert(readerPanel.readyForHandoff());
        assert(clock.year == 2024);
        assert(readerPanel.exceptionCode() == (test.fault == Fault::Exception ? 2 : 0));
    }
    panel.fault = Fault::Noise;
    assert(readerPanel.readPanelClock(valid, clock) == Error::Length);
    assert(!readerPanel.readyForHandoff());
    assert(!readerPanel.recover());
    panel.noise = false;
    assert(readerPanel.recover());
    panel.fault = Fault::None;
    assert(readerPanel.readPanelClock(valid, clock) == Error::None);
    assert(clock.year == 2026 && clock.second == 30);

}
