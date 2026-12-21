#include "Telemetry.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

using namespace riden;

static bool near(double first, double second) {
    return fabs(first - second) < 1e-8;
}

static void testEmptyAndDuplicate() {
    Telemetry telemetry;
    telemetry.interrupt();
    const auto empty = telemetry.stats();
    assert(empty.samples == 0 && empty.durationMs == 0 && empty.gaps == 0);
    assert(empty.outputOnMs == 0 && empty.outputChanges == 0 && empty.modeChanges == 0);
    assert(empty.ampHours == 0 && empty.wattHours == 0);
    assert(telemetry.historySize() == 0);

    assert(telemetry.record(0, 12000, 1000, 12000, true, false));
    assert(!telemetry.record(0, 90000, 90000, 90000, false, true));
    const auto a = telemetry.stats();
    assert(a.samples == 1 && a.durationMs == 0);
    assert(a.voltage.min == 12000 && a.voltage.max == 12000);
    assert(a.current.min == 1000 && a.current.max == 1000);
    assert(a.power.min == 12000 && a.power.max == 12000);
    assert(a.outputChanges == 0 && a.modeChanges == 0);
    assert(telemetry.historyAt(0).output && !telemetry.historyAt(0).constantCurrent);
}

static void testWeightedStatisticsAndStates() {
    Telemetry t;
    assert(t.record(1000, 10000, 1000, 10000, true, false));
    assert(t.record(3000, 20000, 2000, 40000, true, true));
    assert(t.record(4000, 10000, 0, 0, false, false));
    const auto stats = t.stats();
    assert(stats.samples == 3 && stats.durationMs == 3000 && stats.outputOnMs == 3000);
    assert(stats.outputChanges == 1 && stats.modeChanges == 2 && stats.gaps == 0);
    assert(stats.voltage.min == 10000 && stats.voltage.max == 20000);
    assert(stats.current.min == 0 && stats.current.max == 2000);
    assert(stats.power.min == 0 && stats.power.max == 40000);
    assert(near(stats.voltage.average, 15000));
    assert(near(stats.current.average, 4000000.0 / 3000));
    assert(near(stats.power.average, 70000000.0 / 3000));
    assert(near(stats.ampHours, 4000000.0 / 3600000000.0));
    assert(near(stats.wattHours, 70000000.0 / 3600000000.0));
    // Reading statistics twice does not add a tail or any other interval.
    assert(t.stats().durationMs == stats.durationMs);
}

static void testGapAndFailures() {
    Telemetry t;
    assert(t.record(100, 10000, 1000, 10000, true, false));
    assert(t.record(3100, 10000, 1000, 10000, true, false));
    assert(t.record(6101, 20000, 2000, 40000, false, true));
    assert(t.stats().durationMs == 3000 && t.stats().gaps == 1);
    t.interrupt();
    t.interrupt();
    assert(!t.record(6101, 20000, 2000, 40000, false, true));
    assert(t.stats().gaps == 2);
    assert(t.record(6500, 30000, 3000, 90000, true, false));
    assert(t.stats().durationMs == 3000 && t.stats().gaps == 2);
    assert(t.record(7000, 30000, 3000, 90000, true, true));
    auto stats = t.stats();
    assert(stats.durationMs == 3500 && stats.outputOnMs == 3500);
    assert(stats.outputChanges == 0 && stats.modeChanges == 1 && stats.gaps == 2);
    assert(stats.voltage.max == 30000 && stats.current.max == 3000 && stats.power.max == 90000);
    t.interrupt();
    assert(t.record(12000, 5000, 500, 2500, false, false));
    assert(t.stats().gaps == 3 && t.stats().durationMs == 3500);
    assert(t.stats().samples == 6);
    assert(t.stats().voltage.min == 5000);
}

static void testHistoryRing() {
    Telemetry t;
    for (uint32_t i = 0; i < 80; ++i) {
        assert(t.record(i * 1000, i, 2 * i, 3 * i, i % 2, i % 3));
    }
    assert(t.historySize() == 60);
    for (size_t i = 0; i < t.historySize(); ++i) {
        const auto& sample = t.historyAt(i);
        assert(sample.timeMs == (i + 20) * 1000);
        assert(sample.mv == i + 20 && sample.ma == 2 * (i + 20));
        assert(sample.mw == 3 * (i + 20));
        assert(sample.output == bool((i + 20) % 2));
        assert(sample.constantCurrent == bool((i + 20) % 3));
    }
    const auto stats = t.stats();
    assert(stats.samples == 80 && stats.durationMs == 79000);
    assert(stats.voltage.min == 0 && stats.voltage.max == 79);
    assert(near(stats.voltage.average, 39.5));
}

static void testMillisWrapAndLargeInputs() {
    Telemetry t;
    assert(t.record(UINT32_MAX - 500, UINT32_MAX, UINT32_MAX, UINT32_MAX, true, false));
    assert(t.record(499, UINT32_MAX, UINT32_MAX, UINT32_MAX, true, true));
    const auto stats = t.stats();
    assert(stats.durationMs == 1000 && stats.outputOnMs == 1000);
    assert(stats.modeChanges == 1 && stats.gaps == 0);
    assert(near(stats.voltage.average, double(UINT32_MAX)));
    assert(near(stats.current.average, double(UINT32_MAX)));
    assert(near(stats.power.average, double(UINT32_MAX)));
    assert(t.historyAt(0).timeMs == UINT32_MAX - 500);
    assert(t.historyAt(1).timeMs == 499);
}

static void testHourOfOutput() {
    Telemetry t;
    for (uint32_t time = 0; time <= 3600000; time += 1000) {
        assert(t.record(time, 12000, 1000, 12000, true, false));
    }
    const auto stats = t.stats();
    assert(stats.durationMs == 3600000 && stats.outputOnMs == 3600000);
    assert(near(stats.wattHours, 12) && near(stats.ampHours, 1));
}

static void testFastHistoryAndIntegration() {
    Telemetry t;
    // 1 hour at 5 Hz. The narrow excursions must contribute to extrema,
    // power and charge even though the history is sampled once per second.
    for (uint32_t i = 0; i <= 18000; ++i) {
        const bool pulse = i % 5 == 1;
        assert(t.record(i * 200, 12000, pulse ? 2001 : 1001,
                        pulse ? 24012 : 12012, true, pulse));
    }
    const auto stats = t.stats();
    assert(stats.samples == 18001 && stats.durationMs == 3600000);
    assert(stats.outputOnMs == 3600000 && stats.outputChanges == 0);
    assert(stats.modeChanges == 7200 && stats.gaps == 0);
    assert(stats.current.min == 1001 && stats.current.max == 2001);
    assert(near(stats.ampHours, 1.201));
    assert(near(stats.wattHours, 14.412));
    assert(near(stats.current.average, 1201));
    assert(t.historySize() == Telemetry::HistoryCapacity);
    assert(t.historyAt(0).timeMs == 3541800);
    assert(t.historyAt(t.historySize() - 1).timeMs == 3600000);
}

static void testFastGapsAndWrap() {
    Telemetry t;
    const uint32_t start = UINT32_MAX - 400;
    assert(t.record(start, 1000, 1000, 1000, true, false));
    assert(t.record(start + 200, 1000, 1000, 1000, true, false));
    t.interrupt();
    t.interrupt();
    assert(t.record(start + 600, 2000, 2000, 4000, false, true));
    assert(t.record(start + 800, 2000, 2000, 4000, false, true));
    assert(t.historySize() == 1);
    assert(t.historyAt(0).timeMs == start + 800);
    assert(t.stats().durationMs == 400 && t.stats().gaps == 1);
    assert(t.stats().outputOnMs == 200 && t.stats().outputChanges == 0);
    assert(near(t.stats().ampHours, 600000.0 / 3600000000.0));
    assert(near(t.stats().wattHours, 1000000.0 / 3600000000.0));
    assert(t.record(start + 62000, 0, 0, 0, false, false));
    assert(t.historySize() == 1);
    assert(t.stats().durationMs == 400 && t.stats().gaps == 2);
}
int main() {
    testEmptyAndDuplicate();
    testWeightedStatisticsAndStates();
    testGapAndFailures();
    testHistoryRing();
    testMillisWrapAndLargeInputs();
    testHourOfOutput();
    testFastHistoryAndIntegration();
    testFastGapsAndWrap();
    puts("Telemetry native tests OK (8)");
}
