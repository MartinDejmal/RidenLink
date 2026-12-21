#include "RidenModbus.h"
#include "RidenSimulator.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

using namespace riden;

void appendCrc(uint8_t* frame, size_t size) {
    const uint16_t crc = crc16(frame, size - 2);
    frame[size - 2] = static_cast<uint8_t>(crc);
    frame[size - 1] = static_cast<uint8_t>(crc >> 8);
}

enum class Fault { None, WrongAddress, WrongFunction, BadCrc, Exception, Truncated,
                   Disconnected, Late, Delayed, Fragmented, Extra, WrongModel, Protocol7, WrongProtocol, NegativeTemp,
                   FullState, BadLength, BadPower, Transport };

class FaultTransport : public Transport {
public:
    Fault fault = Fault::None;
    unsigned requests = 0;
    uint16_t faultRegister = 0xffff;
    unsigned requestsFast = 0, requestsSettings = 0, requestsSlow = 0;
    bool differentSerial = false, changeSettings = false;
    uint32_t now = 0;
    bool send(const uint8_t* bytes, size_t size) override {
        assert(size == 8);
        assert(bytes[1] == 3);
        assert(allowedRead((uint16_t(bytes[2]) << 8) | bytes[3],
                           (uint16_t(bytes[4]) << 8) | bytes[5]));
        ++requests;
        if (fault == Fault::Transport) return false;
        assert(sim.send(bytes, size));
        offset = length = 0;
        int b;
        while ((b = sim.receive()) >= 0) frame[length++] = static_cast<uint8_t>(b);
        readyAt = now;
        const uint16_t first = (uint16_t(bytes[2]) << 8) | bytes[3];
        if (first == 519) ++requestsFast;
        if (first == 516) ++requestsSettings;
        if (first == 515 && bytes[5] == 1) ++requestsSlow;
        if (first == 0 && differentSerial) { frame[6] ^= 1; appendCrc(frame, length); }
        if (changeSettings && (first == 516 || first == 538)) {
            frame[3] = 0x07; frame[4] = 0xD0;
            appendCrc(frame, length);
        }
        if (faultRegister != 0xffff && first != faultRegister) return true;
        switch (fault) {
        case Fault::WrongAddress: frame[0] = 2; appendCrc(frame, length); break;
        case Fault::WrongFunction: frame[1] = 4; appendCrc(frame, length); break;
        case Fault::BadCrc: frame[length - 1] ^= 0x80; break;
        case Fault::Exception:
            frame[1] = 0x83; frame[2] = 2; length = 5; appendCrc(frame, length); break;
        case Fault::Truncated: length -= 2; break;
        case Fault::Disconnected: length = 0; break;
        case Fault::Late: readyAt += 30; break;
        case Fault::Delayed: readyAt += 10; break;
        case Fault::Fragmented: break;
        case Fault::Extra: frame[length++] = 0xff; break;
        case Fault::WrongModel: if (first == 0) { frame[4] ^= 1; appendCrc(frame, length); } break;
        case Fault::WrongProtocol: if (first == 512) { frame[6] = 9; appendCrc(frame, length); } break;
        case Fault::Protocol7: if (first == 512) { frame[6] = 7; appendCrc(frame, length); } break;
        case Fault::NegativeTemp:
            if (first == 527) { frame[3] = 0xff; frame[4] = 0xf6; appendCrc(frame, length); }
            break;
        case Fault::FullState:
            if (first == 525) { frame[3] = 0x43; frame[4] = 8; appendCrc(frame, length); }
            break;
        case Fault::BadLength: frame[2] ^= 2; appendCrc(frame, length); break;
        case Fault::BadPower:
            if (first == 515) {
                memset(frame + 15, 0xff, 4);
                appendCrc(frame, length);
            }
            break;
        case Fault::None: case Fault::Transport: break;
        }
        return true;
    }
    int receive() override {
        if (int32_t(now - readyAt) < 0 || offset >= length) return -1;
        if (fault == Fault::Fragmented) readyAt = now + 1;
        return frame[offset++];
    }

private:
    SimulatorTransport sim;
    uint8_t frame[32] = {};
    size_t length = 0, offset = 0;
    uint32_t readyAt = 0;
};

void run(FaultTransport& transport, Poller& poller, uint32_t start, uint32_t duration) {
    for (uint32_t elapsed = 0; elapsed < duration; ++elapsed) {
        transport.now = start + elapsed;
        poller.tick(transport.now);
    }
}

void checkFault(Fault fault, Error expected) {
    FaultTransport transport;
    Poller poller(transport, 1, 100, 25, 5);
    run(transport, poller, 0, 100);
    assert(poller.hasSnapshot());
    assert(poller.sequence() == 1);
    const uint32_t validTime = poller.snapshotTimeMs();
    transport.fault = fault;
    run(transport, poller, 100, 200);
    assert(poller.lastError() == expected);
    if (expected == Error::Exception) assert(poller.exceptionCode() == 2);
    assert(poller.hasSnapshot() && poller.sequence() == 1);
    assert(poller.snapshotTimeMs() == validTime);
    assert(poller.snapshot().outputVoltageMv == 12340);
    const auto& diagnostic = poller.diagnostics();
    assert(diagnostic.completedCycles == diagnostic.successfulCycles + diagnostic.failedCycles);
    assert(diagnostic.successfulCycles == 1 && diagnostic.failedCycles == poller.failures);
    assert(diagnostic.count(Error::None) == 1);
    assert(diagnostic.count(expected) == diagnostic.failedCycles);
    assert(diagnostic.lastFailure == expected);
    assert(diagnostic.lastFailedRegister == poller.failedRegister);
    assert(diagnostic.lastFailureExceptionCode == poller.exceptionCode());
    assert(diagnostic.lastFailureMs == diagnostic.lastCycleEndedMs);
    assert(diagnostic.minCycleDurationMs <= diagnostic.lastCycleDurationMs);
    assert(diagnostic.maxCycleDurationMs >= diagnostic.lastCycleDurationMs);
    const uint32_t failureTime = diagnostic.lastFailureMs;
    const uint32_t failureCount = diagnostic.failedCycles;
    transport.fault = Fault::None;
    run(transport, poller, 300, 200);
    assert(poller.lastError() == Error::None && poller.sequence() > 1);
    assert(diagnostic.successfulCycles == poller.sequence());
    assert(diagnostic.failedCycles == failureCount);
    assert(diagnostic.lastFailure == expected && diagnostic.lastFailureMs == failureTime);
    unsigned total = 0;
    for (size_t i = 0; i < ErrorCount; ++i) total += diagnostic.errorCounts[i];
    assert(total == diagnostic.completedCycles);
}

int main() {
    // Independent FC03 request vector, four words starting at 80.
    const uint8_t example[] = {1, 3, 0, 80, 0, 4};
    assert(crc16(example, sizeof(example)) == 0x1844);
    // Published RD6006 FC03 response, including the low-byte-first CRC.
    const uint8_t response[] = {1, 3, 8, 1, 0xf4, 0x0b, 0xc2, 2, 0xbb, 0x0f, 0x96, 0x6d, 0x7d};
    uint16_t words[4];
    uint8_t exception = 0;
    assert(parseReadResponse(response, sizeof(response), 1, 4, words, exception) == Error::None);
    assert(words[0] == 500 && words[1] == 3010 && words[2] == 699 && words[3] == 3990);
    // Standard independent CRC-16/MODBUS check value.
    const uint8_t check[] = {'1','2','3','4','5','6','7','8','9'};
    assert(crc16(check, sizeof(check)) == 0x4b37);
    uint8_t request[8];
    assert(makeReadRequest(1, 0, 4, request));
    assert(!makeReadRequest(0, 0, 4, request));
    assert(!makeReadRequest(248, 0, 4, request));
    assert(!makeReadRequest(1, 523, 2, request));
    assert(!makeReadRequest(1, 563, 1, request));
    assert(!makeReadRequest(1, 15, 1, request));
    assert(!makeReadRequest(1, 256, 1, request));

    FaultTransport legacy;
    legacy.fault = Fault::Protocol7;
    Poller v7(legacy);
    run(legacy, v7, 0, 100);
    assert(v7.hasSnapshot() && legacy.requests == 5 && !v7.failures);
    const auto& ms = v7.snapshot();
    assert(ms.protocolVersion == 7 && ms.temperatureC == 28 && ms.inputVoltageMv == 28750);
    assert(!ms.outputEnabled && !ms.constantCurrent && !ms.outputVoltageMv);
    assert(ms.setVoltageMv == 3300 && ms.setCurrentMa == 750);
    assert(!ms.externalTemperatureRead && !ms.externalTemperatureInRange);
    FaultTransport transport;
    Poller poller(transport, 1, 100, 25, 5);
    assert(!poller.hasSnapshot());
    assert(poller.diagnostics().completedCycles == 0 && poller.diagnostics().lastFailure == Error::None);
    run(transport, poller, 0, 100);
    assert(poller.lastError() == Error::None && poller.hasSnapshot());
    assert(poller.sequence() == 1 && transport.requests == 6);
    const Snapshot& sample = poller.snapshot();
    assert(sample.model == 60062 && sample.serial == 0x1234abcd);
    assert(sample.firmwareVersion == 142 && sample.protocolVersion == 8);
    assert(sample.firmwareExtension == 0x7001);
    assert(sample.setVoltageMv == 12500 && sample.setCurrentMa == 1500);
    assert(sample.outputVoltageMv == 12340 && sample.outputCurrentMa == 1234);
    assert(sample.inputVoltageMv == 48000 && sample.outputPowerMw == 15230);
    assert(sample.outputEnabled && !sample.constantCurrent && sample.protectionState == 0);
    assert(sample.temperatureC == 32 && sample.ovpMv == 14000 && sample.ocpMa == 2000);
    assert(sample.oppMw == 22000);
    assert(sample.externalTemperatureRead && sample.externalTemperatureInRange);
    assert(sample.externalTemperatureC == 24);
    const auto& stats = poller.diagnostics();
    assert(stats.completedCycles == 1 && stats.successfulCycles == 1 && stats.failedCycles == 0);
    assert(stats.lastCycleDurationMs == 41 && stats.minCycleDurationMs == 41 && stats.maxCycleDurationMs == 41);
    assert(stats.lastCycleEndedMs == poller.snapshotTimeMs());

    transport.fault = Fault::NegativeTemp;
    run(transport, poller, 100, 150);
    assert(poller.snapshot().temperatureC == -10);
    transport.fault = Fault::FullState;
    run(transport, poller, 250, 150);
    assert(poller.snapshot().constantCurrent && poller.snapshot().outputEnabled);
    assert(poller.snapshot().protectionState == 8 && poller.snapshot().stateRaw == 0x4308);

    // A three-group physical poller preserves fast sample timestamps while
    // publishing settings and slow data with independent age and validity.
    FaultTransport split;
    Poller rapid(split, 1, 1000, 25, 5, true);
    run(split, rapid, 0, 1000);
    assert(rapid.splitRatesActive() && rapid.controlFresh(999));
    assert(rapid.sequence() == 5 && split.requestsFast == 4);
    assert(split.requestsSettings == 1 && split.requestsSlow == 0);
    assert(rapid.group(PollGroup::Fast).sequence == 5);
    assert(rapid.group(PollGroup::Settings).sequence == 2);
    assert(rapid.group(PollGroup::Slow).sequence == 1);
    assert(rapid.snapshot().setVoltageMv == 12500 && rapid.snapshot().outputVoltageMv == 12340);
    run(split, rapid, 1000, 1000);
    assert(split.requestsFast == 9 && split.requestsSettings == 3 && split.requestsSlow == 1);
    assert(rapid.controlFresh(1999));
    const auto settingsSeq = rapid.group(PollGroup::Settings).sequence;
    const auto settingsTime = rapid.group(PollGroup::Settings).timeMs;
    split.changeSettings = true;
    split.faultRegister = 538;
    split.fault = Fault::Disconnected;
    run(split, rapid, 2000, 1000);
    assert(rapid.groupFresh(PollGroup::Fast, 2999));
    assert(!rapid.groupFresh(PollGroup::Settings, 2999) && !rapid.controlFresh(2999));
    assert(rapid.group(PollGroup::Settings).timeoutCount == 2);
    assert(rapid.group(PollGroup::Settings).sequence == settingsSeq);
    assert(rapid.group(PollGroup::Settings).timeMs == settingsTime);
    assert(rapid.group(PollGroup::Settings).lastError == Error::Timeout);
    assert(rapid.snapshot().setVoltageMv == 12500 && rapid.snapshot().ovpMv == 14000);
    split.fault = Fault::None;
    run(split, rapid, 3000, 1000);
    assert(rapid.controlFresh(3999));
    assert(rapid.snapshot().setVoltageMv == 20000 && rapid.snapshot().ovpMv == 20000);
    assert(!rapid.controlFresh(7000));
    // Known identity change invalidates all groups until a complete scan.
    const uint32_t previousSerial = rapid.snapshot().serial;
    split.differentSerial = true;
    run(split, rapid, 4000, 100);
    assert(rapid.snapshot().serial != previousSerial || !rapid.controlFresh(4099));
    run(split, rapid, 4100, 900);
    assert(rapid.snapshot().serial != previousSerial && rapid.controlFresh(4999));

    split.faultRegister = 525;
    split.fault = Fault::FullState;
    run(split, rapid, 5000, 1000);
    assert(rapid.snapshot().protectionState == 8 && rapid.snapshot().outputEnabled &&
           rapid.snapshot().constantCurrent);
    split.fault = Fault::BadCrc;
    const uint32_t previousSample = rapid.snapshotTimeMs();
    run(split, rapid, 6000, 1000);
    assert(!rapid.groupFresh(PollGroup::Fast, 6999) && !rapid.controlFresh(6999));
    assert(rapid.group(PollGroup::Fast).lastError == Error::Crc);
    assert(rapid.snapshotTimeMs() == previousSample);
    assert(rapid.groupFresh(PollGroup::Settings, 6999));
    assert(rapid.groupFresh(PollGroup::Slow, 6999));

    // The enabled option still falls back to one complete cycle for protocol 7.
    FaultTransport splitLegacy;
    splitLegacy.fault = Fault::Protocol7;
    Poller splitV7(splitLegacy, 1, 1000, 25, 5, true);
    run(splitLegacy, splitV7, 0, 1000);
    assert(!splitV7.splitRatesActive() && splitLegacy.requests == 5);
    assert(splitV7.group(PollGroup::Fast).sequence == 1 &&
           splitV7.group(PollGroup::Settings).sequence == 1 &&
           splitV7.group(PollGroup::Slow).sequence == 1);

    // Independent group elapsed-time comparisons also survive millis rollover.
    FaultTransport rolloverSplit;
    Poller rollover(rolloverSplit, 1, 1000, 25, 5, true);
    run(rolloverSplit, rollover, UINT32_MAX - 100, 1000);
    assert(rollover.sequence() == 5 && rollover.controlFresh(898));

    checkFault(Fault::WrongAddress, Error::Address);
    checkFault(Fault::WrongFunction, Error::Function);
    checkFault(Fault::BadCrc, Error::Crc);
    checkFault(Fault::Exception, Error::Exception);
    checkFault(Fault::Truncated, Error::Length);
    checkFault(Fault::Disconnected, Error::Timeout);
    checkFault(Fault::Late, Error::Timeout);
    checkFault(Fault::Extra, Error::Crc);
    checkFault(Fault::WrongModel, Error::UnsupportedDevice);
    checkFault(Fault::WrongProtocol, Error::UnsupportedDevice);
    checkFault(Fault::BadLength, Error::Length);
    checkFault(Fault::BadPower, Error::InvalidData);
    checkFault(Fault::Transport, Error::Transport);

    FaultTransport delayed;
    Poller delayedPoller(delayed, 1, 100, 50, 5);
    delayed.fault = Fault::Delayed;
    run(delayed, delayedPoller, 0, 150);
    assert(delayedPoller.hasSnapshot());
    FaultTransport fragmented;
    Poller fragmentedPoller(fragmented, 1, 100, 50, 5);
    fragmented.fault = Fault::Fragmented;
    run(fragmented, fragmentedPoller, 0, 150);
    assert(fragmentedPoller.hasSnapshot());

    // Time counter wraps during a running poll.
    FaultTransport wrapTransport;
    Poller wrapPoller(wrapTransport, 1, 100, 25, 5);
    run(wrapTransport, wrapPoller, UINT32_MAX - 20u, 100);
    assert(wrapPoller.hasSnapshot());
    assert(wrapPoller.diagnostics().lastCycleDurationMs == 41);
    assert(wrapPoller.diagnostics().lastCycleEndedMs == wrapPoller.snapshotTimeMs());

    // A receive buffer first examined at the timeout cannot be accepted.
    // The test also covers a timeout occurring across millis() rollover.
    FaultTransport deadlineTransport;
    Poller deadlinePoller(deadlineTransport, 1, 100, 25, 5);
    deadlineTransport.fault = Fault::Late;
    run(deadlineTransport, deadlinePoller, UINT32_MAX - 10u, 6);
    deadlineTransport.now += 30;
    deadlinePoller.tick(deadlineTransport.now);
    assert(deadlinePoller.lastError() == Error::Timeout);
    assert(deadlinePoller.diagnostics().failedCycles == 1);
    assert(deadlinePoller.diagnostics().lastCycleDurationMs == 30);
    assert(deadlinePoller.diagnostics().lastFailureMs == deadlineTransport.now);
    assert(!deadlinePoller.hasSnapshot());

    // The simulated v8 probe can return a negative value in or outside the
    // manufacturer's specified range; either raw value must be preserved.
    SimulatorTransport probeTransport(1, 8, -8);
    Poller probePoller(probeTransport);
    for (unsigned now = 0; now < 100; ++now) probePoller.tick(now);
    assert(probePoller.hasSnapshot() && probePoller.snapshot().externalTemperatureRead);
    assert(probePoller.snapshot().externalTemperatureInRange);
    assert(probePoller.snapshot().externalTemperatureC == -8);

    // Illustrative out-of-range value; not a verified disconnection sentinel.
    SimulatorTransport outOfRangeTransport(1, 8, -127);
    Poller outOfRangePoller(outOfRangeTransport);
    for (unsigned now = 0; now < 100; ++now) outOfRangePoller.tick(now);
    assert(outOfRangePoller.hasSnapshot() && outOfRangePoller.snapshot().externalTemperatureRead);
    assert(!outOfRangePoller.snapshot().externalTemperatureInRange);
    assert(outOfRangePoller.snapshot().externalTemperatureC == -127);

    SimulatorTransport v7Transport(1, 7);
    Poller legacyProbe(v7Transport);
    for (unsigned now = 0; now < 100; ++now) legacyProbe.tick(now);
    assert(legacyProbe.hasSnapshot() && legacyProbe.snapshot().protocolVersion == 7);
    assert(!legacyProbe.snapshot().externalTemperatureRead);

    puts("RD6006 read-only codec and poller: OK");
}
