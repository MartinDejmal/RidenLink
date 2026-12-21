#pragma once

#include "RidenWriteSession.h"

namespace riden {

constexpr uint16_t MemoryFirstRegister = 920;
constexpr uint16_t MemoryRegisterCount = 60;
constexpr size_t MemorySlotCount = 10;
constexpr uint16_t PanelClockFirstRegister = 48;
constexpr uint16_t PanelClockRegisterCount = 6;

struct PanelClock {
    uint16_t year, month, day, hour, minute, second;
};

struct PanelSettings {
    uint16_t brightness;
    bool muted;
    uint16_t language;
    bool logo;
};

struct MemorySlot {
    uint32_t voltageMv, currentMa, ovpMv, ocpMa, oppMw;
};

struct MemoryBank {
    MemorySlot slots[MemorySlotCount];
};

bool supportsMemories(const Snapshot& snapshot);

// The caller owns the transport exclusively and passes a fresh verified identity.
// A bank is replaced only upon a complete, validated response.
class MemoryReader {
public:
    MemoryReader(Transport& transport, uint32_t (*millisFn)(), void (*yieldFn)(),
                 uint8_t address = 1);
    Error read(const Snapshot& identity, MemoryBank& bank);
    // Shares the memory reader quarantine. The caller must pass a fresh OFF snapshot.
    Error readPanelClock(const Snapshot& identity, PanelClock& clock);
    Error readPanelSettings(const Snapshot& identity, PanelSettings& settings);
    WriteOutcome writePanelSettings(const Snapshot& identity, const PanelSettings& previous, const PanelSettings& settings);
    WriteOutcome writePanelClock(const Snapshot& identity, const PanelClock& clock);
    WriteOutcome writeMemory(const Snapshot& identity, uint8_t slot, const MemorySlot& previous, const MemorySlot& desired);
    WriteOutcome writeProtections(const Snapshot& identity, uint32_t ovpMv, uint32_t ocpMa, uint32_t oppMw);
    uint8_t exceptionCode() const { return exceptionCode_; }
    bool readyForHandoff() const { return ready_; }
    // Retry quiet/drain after an unsuccessful quarantine; sends no frames.
    bool recover();

private:
    bool freshOff(const Snapshot& identity, Snapshot& observed);
    WriteOutcome writeWord(const Snapshot& identity, uint16_t reg, uint16_t value);
    WriteOutcome writeSlot(const Snapshot& identity, uint8_t slot, const MemorySlot& previous, const MemorySlot& desired);
    bool drain(uint32_t minimumMs);
    Error receive(uint16_t count, uint16_t* words);
    Error readWords(uint16_t first, uint16_t count, uint16_t* words);

    Transport& transport_;
    uint32_t (*millisFn_)();
    void (*yieldFn_)();
    uint8_t address_;
    uint8_t exceptionCode_ = 0;
    bool ready_ = true;
};

} // namespace riden
