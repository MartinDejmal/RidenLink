#pragma once

#include "RidenModbus.h"
#ifdef RIDEN_WRITE_TEST
#include "RidenSimulator.h"
#endif

namespace riden {

enum class WriteAction { Set, Enable, Disable };
enum class WriteOutcome { Acknowledged, Rejected, Unknown };

// Check the compile-time authorization, register, value, address and CRC.
bool allowedWriteRequest(const uint8_t* bytes, size_t size);

class WriteSession {
public:
    // The caller must exclusively own the transport until the call returns.
    // millisFn is monotonic modulo 2^32; yieldFn must not re-enter the session or poller.
    WriteSession(Transport& transport, uint32_t (*millisFn)(), void (*yieldFn)(), uint8_t address = 1);
#ifdef RIDEN_WRITE_TEST
    explicit WriteSession(SimulatorTransport& simulator, uint8_t address = 1);
#endif
    bool read(Snapshot& snapshot);
    WriteOutcome execute(WriteAction action, uint32_t voltageMv, uint32_t currentMa,
                         const Snapshot& before);
    Error lastReadError() const { return lastReadError_; }
    uint16_t lastFailedRegister() const { return failedRegister_; }

private:
    enum class Register { Voltage, Current, Output };
    uint32_t now() const;
    void wait();
    bool drain(uint32_t minimumMs);
    WriteOutcome write(Register target, uint16_t value);
    WriteOutcome step(Register target, uint16_t value, Snapshot& expected);
    Transport& transport_;
    uint32_t (*millisFn_)();
    void (*yieldFn_)();
#ifdef RIDEN_WRITE_TEST
    SimulatorTransport* simulator_ = nullptr;
    uint32_t simulatedMs_ = 0;
#endif
    uint8_t address_;
    Error lastReadError_;
    uint16_t failedRegister_;
};

} // namespace riden
