#include "Telemetry.h"

namespace riden {

constexpr size_t Telemetry::HistoryCapacity;
constexpr uint32_t Telemetry::MaxGapMs;
constexpr uint32_t Telemetry::HistoryIntervalMs;

void Telemetry::updateExtrema(ChannelStats& channel, uint32_t value, bool first) {
    if (first || value < channel.min) channel.min = value;
    if (first || value > channel.max) channel.max = value;
}

double Telemetry::integral(uint32_t previous, uint32_t current, uint32_t durationMs) {
    // The sample endpoints are treated as a line segment; convert before adding
    // to avoid integer overflow even with arbitrary uint32_t input values.
    return (double(previous) + double(current)) * 0.5 * durationMs;
}

bool Telemetry::record(uint32_t timeMs, uint32_t mv, uint32_t ma, uint32_t mw,
                       bool output, bool constantCurrent) {
    if (stats_.samples != 0) {
        const TelemetrySample& previous = previous_;
        const uint32_t delta = timeMs - previous.timeMs;
        if (delta == 0) return false;
        if (continuous_ && delta <= MaxGapMs) {
            stats_.durationMs += delta;
            voltageIntegral_ += integral(previous.mv, mv, delta);
            currentIntegral_ += integral(previous.ma, ma, delta);
            powerIntegral_ += integral(previous.mw, mw, delta);
            // Digital states are held at their last observed value until the
            // next valid sample. The actual transition instant is unobserved.
            if (previous.output) stats_.outputOnMs += delta;
            if (previous.output != output) ++stats_.outputChanges;
            if (previous.constantCurrent != constantCurrent) ++stats_.modeChanges;
        } else if (continuous_) {
            ++stats_.gaps;
        }
    }

    const bool first = stats_.samples == 0;
    updateExtrema(stats_.voltage, mv, first);
    updateExtrema(stats_.current, ma, first);
    updateExtrema(stats_.power, mw, first);
    ++stats_.samples;

    previous_ = {timeMs, mv, ma, mw, output, constantCurrent};
    recordHistory(previous_);
    continuous_ = true;
    return true;
}

void Telemetry::recordHistory(const TelemetrySample& sample) {
    // Replace the newest point in the same interval. Keep the actual acquisition
    // timestamp, so a failed poll cannot fabricate a point in a missing interval.
    if (!count_) bucketStartMs_ = sample.timeMs;
    const uint32_t sinceBucket = sample.timeMs - bucketStartMs_;
    if (count_ && sinceBucket < HistoryIntervalMs) {
        history_[(next_ + HistoryCapacity - 1) % HistoryCapacity] = sample;
    } else {
        bucketStartMs_ += sinceBucket / HistoryIntervalMs * HistoryIntervalMs;
        history_[next_] = sample;
        next_ = (next_ + 1) % HistoryCapacity;
        if (count_ < HistoryCapacity) ++count_;
    }
    // Remove points older than the rolling history window when new data arrives.
    while (count_ > 1 && sample.timeMs - historyAt(0).timeMs >= HistoryCapacity * HistoryIntervalMs)
        --count_;
}

void Telemetry::interrupt() {
    if (continuous_) ++stats_.gaps;
    continuous_ = false;
}

const TelemetrySample& Telemetry::historyAt(size_t index) const {
    return history_[(next_ + HistoryCapacity - count_ + index) % HistoryCapacity];
}

TelemetryStats Telemetry::stats() const {
    TelemetryStats result = stats_;
    if (result.durationMs != 0) {
        const double duration = double(result.durationMs);
        result.voltage.average = voltageIntegral_ / duration;
        result.current.average = currentIntegral_ / duration;
        result.power.average = powerIntegral_ / duration;
    }
    // 1 Wh (or Ah) = 1000 mW (or mA) * 3,600,000 ms.
    constexpr double milliUnitMsPerHour = 3600000000.0;
    result.wattHours = powerIntegral_ / milliUnitMsPerHour;
    result.ampHours = currentIntegral_ / milliUnitMsPerHour;
    return result;
}

} // namespace riden
