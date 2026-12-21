#pragma once

#include <stddef.h>
#include <stdint.h>

namespace riden {

enum class Error {
    None, Timeout, Address, Function, Length, Crc, Exception, Transport,
    InvalidData, UnsupportedDevice
};

constexpr size_t ErrorCount = 10;

struct PollDiagnostics {
    uint32_t completedCycles, successfulCycles, failedCycles;
    uint32_t lastCycleDurationMs, minCycleDurationMs, maxCycleDurationMs;
    uint32_t lastCycleEndedMs, lastFailureMs;
    Error lastFailure;
    uint16_t lastFailedRegister;
    uint8_t lastFailureExceptionCode;
    uint32_t errorCounts[ErrorCount];

    uint32_t count(Error error) const {
        const size_t index = static_cast<size_t>(error);
        return index < ErrorCount ? errorCounts[index] : 0;
    }
};

enum class PollGroup : uint8_t { Fast, Settings, Slow };
constexpr size_t PollGroupCount = 3;

struct PollGroupDiagnostics {
    bool valid;
    uint32_t timeMs, sequence;
    uint32_t completedCycles, successfulCycles, failedCycles, timeoutCount;
    Error lastError;
    uint32_t errorCounts[ErrorCount];
};

struct Snapshot {
    uint16_t model;
    uint32_t serial;
    uint16_t firmwareVersion, protocolVersion, firmwareExtension;
    uint32_t setVoltageMv, setCurrentMa, inputVoltageMv, outputVoltageMv;
    uint32_t outputCurrentMa, outputPowerMw;
    uint16_t stateRaw;
    uint8_t protectionState;
    bool outputEnabled, constantCurrent;
    int16_t temperatureC;
    uint32_t ovpMv, ocpMa, oppMw, orpRaw, uvpMv, ucpMa, ucptRaw;
    // The device does not document a probe-present flag or missing-probe code.
    int16_t externalTemperatureC;
    bool externalTemperatureRead;
    bool externalTemperatureInRange;
};

// Only the selected, side-effect-free reads are encodable.
bool allowedRead(uint16_t first, uint16_t count);
uint16_t crc16(const uint8_t* bytes, size_t size);
bool makeReadRequest(uint8_t address, uint16_t first, uint16_t count,
                     uint8_t (&request)[8]);
Error parseReadResponse(const uint8_t* frame, size_t size, uint8_t address,
                        uint16_t count, uint16_t* words, uint8_t& exceptionCode);

class Transport {
public:
    virtual ~Transport() {}
    // Accept a complete 8-byte request without waiting for a response.
    virtual bool send(const uint8_t* bytes, size_t size) = 0;
    // Return a byte in [0,255], or -1 if no byte is currently available.
    virtual int receive() = 0;
};

class Poller {
public:
    Poller(Transport& transport, uint8_t address = 1,
           uint32_t intervalMs = 1000, uint32_t timeoutMs = 250,
           uint32_t quietMs = 5, bool splitRates = false);
    void tick(uint32_t nowMs);
    bool hasSnapshot() const { return hasSnapshot_; }
    const Snapshot& snapshot() const { return snapshot_; }
    uint32_t snapshotTimeMs() const { return snapshotTimeMs_; }
    uint32_t sequence() const { return sequence_; }
    Error lastError() const { return lastError_; }
    uint8_t exceptionCode() const { return exceptionCode_; }
    const PollDiagnostics& diagnostics() const { return diagnostics_; }
    const PollGroupDiagnostics& group(PollGroup group) const { return groups_[static_cast<size_t>(group)]; }
    bool groupFresh(PollGroup group, uint32_t nowMs) const;
    bool controlFresh(uint32_t nowMs) const;
    bool splitRatesActive() const { return splitRates_ && hasSnapshot_ && snapshot_.protocolVersion == 8; }
    // Last CRC-checked identity words, even when the map is unsupported.
    uint16_t detectedModel = 0, detectedFirmware = 0, detectedProtocol = 0;
    uint16_t failedRegister = 0;
    uint32_t failures = 0;
    bool busy() const { return stage_ != Stage::Idle; }
    // Publish a complete, verified snapshot from an exclusive external read.
    bool adopt(const Snapshot& snapshot, uint32_t nowMs, uint32_t readDurationMs = 0);
    // A failed cycle must complete its quarantine before another owner transmits.
    bool readyForHandoff(uint32_t nowMs) const {
        return !busy() && (!initialized_ || (nowMs - lastActivityMs_ >= quietMs_ &&
               (!failed_ || nowMs - cycleEndMs_ >= timeoutMs_)));
    }

private:
    enum class Stage { Idle, BetweenReads, Reading };
    void fail(Error error, uint32_t nowMs, uint8_t exception = 0);
    void recordCycle(Error error, uint32_t nowMs);
    void recordGroups(Error error, uint32_t nowMs);
    bool chooseCycle(uint32_t nowMs);
    uint16_t activeFirst() const;
    uint16_t activeCount() const;
    size_t activeBlockCount() const;
    Error decodeBlock(const uint16_t* words);
    void startRequest(uint32_t nowMs);

    Transport& transport_;
    uint8_t address_;
    uint32_t intervalMs_, timeoutMs_, quietMs_;
    Snapshot snapshot_, pending_;
    bool hasSnapshot_, initialized_, failed_;
    uint32_t snapshotTimeMs_, sequence_, lastActivityMs_, cycleEndMs_, requestMs_;
    uint32_t cycleStartMs_;
    bool splitRates_, fullCycle_ = true, needFull_ = true;
    PollGroup activeGroup_ = PollGroup::Fast;
    PollGroupDiagnostics groups_[PollGroupCount]{};
    uint32_t groupLastStart_[PollGroupCount]{};
    PollDiagnostics diagnostics_;
    Stage stage_;
    Error lastError_;
    uint8_t exceptionCode_, block_;
    uint8_t frame_[21];
    size_t frameSize_;
};

} // namespace riden
