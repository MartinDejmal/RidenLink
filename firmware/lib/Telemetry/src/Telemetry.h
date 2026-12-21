#pragma once

#include <stddef.h>
#include <stdint.h>

namespace riden {

struct TelemetrySample {
    uint32_t timeMs, mv, ma, mw;
    bool output, constantCurrent;
};

struct ChannelStats {
    uint32_t min, max;
    double average;
};

struct TelemetryStats {
    uint64_t samples, durationMs, outputOnMs, outputChanges, modeChanges, gaps;
    ChannelStats voltage, current, power;
    double wattHours, ampHours;
};

class Telemetry {
public:
    static constexpr size_t HistoryCapacity = 60;
    static constexpr uint32_t MaxGapMs = 3000;
    static constexpr uint32_t HistoryIntervalMs = 1000;

    // Accept a new complete sample in acquisition order. Repeated timestamps
    // (the same acquisition) are ignored. Unsigned subtraction supports millis wrap.
    bool record(uint32_t timeMs, uint32_t mv, uint32_t ma, uint32_t mw,
                bool output, bool constantCurrent);

    // Signal a failed acquisition immediately, even if a new valid sample follows
    // within MaxGapMs. The next valid sample starts a new continuous interval.
    void interrupt();

    size_t historySize() const { return count_; }
    // Latest real acquisition per one-second history interval, independent of
    // the frequency of integrator samples. Chronological order, oldest first.
    // Requires index < historySize().
    const TelemetrySample& historyAt(size_t index) const;

    // Session minima and maxima include every accepted sample. Averages are
    // defined only when durationMs > 0. No tail after the most recent sample is
    // extrapolated. Output transitions are counted only within continuous data.
    TelemetryStats stats() const;

private:
    static void updateExtrema(ChannelStats& channel, uint32_t value, bool first);
    static double integral(uint32_t previous, uint32_t current, uint32_t durationMs);
    void recordHistory(const TelemetrySample& sample);

    TelemetrySample history_[HistoryCapacity]{};
    TelemetrySample previous_{};
    uint32_t bucketStartMs_ = 0;
    size_t next_ = 0;
    size_t count_ = 0;
    bool continuous_ = false;
    TelemetryStats stats_{};
    double voltageIntegral_ = 0;
    double currentIntegral_ = 0;
    double powerIntegral_ = 0;
};

} // namespace riden
