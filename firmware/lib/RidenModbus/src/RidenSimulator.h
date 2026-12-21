#pragma once

#include "RidenModbus.h"

namespace riden {

// Deterministic simulated RD6006 (unit address 1 by default).
// Accepts only the same FC03 requests as the production poller.
class SimulatorTransport : public Transport {
public:
    explicit SimulatorTransport(uint8_t address = 1, uint16_t protocolVersion = 8,
                                int16_t externalTemperatureC = 24);
    bool send(const uint8_t* bytes, size_t size) override;
    int receive() override;

#ifdef RIDEN_WRITE_TEST
    enum class WriteFault { None, Reject, Lost, Late, WrongEcho, Corrupt, Ignore, Extra, Truncated, WrongAddress, WrongFunction };
    void panel(uint16_t voltageRaw, uint16_t currentRaw, bool enabled);
    void protections(uint16_t ovp, uint16_t ocp, uint32_t opp) {
        ovpRaw_ = ovp; ocpRaw_ = ocp; oppRaw_ = opp;
    }
    // Fault is applied to the selected future attempted write (1 = next).
    void fault(WriteFault value, unsigned after = 1) { fault_ = value; faultAfter_ = after; }
    void advance(uint32_t nowMs) { nowMs_ = nowMs; }
    unsigned writes() const { return writes_; }
    void loseStartupProtocolRead() { lose512_ = true; }
#endif

private:
#ifdef RIDEN_WRITE_TEST
    bool sendWrite(const uint8_t* bytes);
    uint16_t voltageRaw_ = 1250, currentRaw_ = 1500;
    uint16_t ovpRaw_ = 2800, ocpRaw_ = 4000;
    uint32_t oppRaw_ = 11200;
    bool outputEnabled_ = false, lose512_ = false;
    uint32_t nowMs_ = 0, readyMs_ = 0;
    unsigned writes_ = 0, faultAfter_ = 0;
    WriteFault fault_ = WriteFault::None;
#endif
    uint8_t address_;
    uint16_t protocolVersion_;
    int16_t externalTemperatureC_;
    uint8_t response_[125];
    size_t size_, offset_;
};

} // namespace riden
