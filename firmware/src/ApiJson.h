#pragma once
#include <Arduino.h>
#include <Telemetry.h>
#include <RidenModbus.h>

inline void appendDiagnostics(String& out, const riden::PollDiagnostics& d) {
  out += F(",\"cycle_min_ms\":"); out += d.minCycleDurationMs;
  out += F(",\"cycle_max_ms\":"); out += d.maxCycleDurationMs;
  out += F(",\"cycle_last_ms\":"); out += d.lastCycleDurationMs;
  out += F(",\"last_error\":"); out += unsigned(d.lastFailure);
  out += F(",\"last_error_age_ms\":");
  if (d.failedCycles) out += uint32_t(millis() - d.lastFailureMs);
  else out += F("null");
  out += F(",\"crc_errors\":"); out += d.count(riden::Error::Crc);
  out += F(",\"timeouts\":"); out += d.count(riden::Error::Timeout);
  out += F(",\"success_pct\":");
  if (d.completedCycles) out += String(100.0*d.successfulCycles/d.completedCycles, 3);
  else out += F("null");
  out += F(",\"error_counts\":[");
  for (size_t i = 1; i < riden::ErrorCount; ++i) {
    if (i > 1) out += ',';
    out += d.errorCounts[i];
  }
  out += ']';
}

inline void appendChannel(String& out, const riden::ChannelStats& channel,
                          const riden::TelemetryStats& stats) {
  if (!stats.samples) {
    out += F("{\"min\":null,\"max\":null,\"avg\":null}");
    return;
  }
  out += F("{\"min\":"); out += String(channel.min/1000.0, 3);
  out += F(",\"max\":"); out += String(channel.max/1000.0, 3);
  out += F(",\"avg\":");
  if (stats.durationMs) out += String(channel.average/1000.0, 5);
  else out += F("null");
  out += '}';
}

inline String statisticsJson(const char* source, const riden::TelemetryStats& s) {
  String out;
  out.reserve(640);
  out += F("{\"source\":\""); out += source;
  out += F("\",\"samples\":"); out += String(s.samples);
  out += F(",\"covered_ms\":"); out += String(s.durationMs);
  out += F(",\"output_ms\":"); out += String(s.outputOnMs);
  out += F(",\"energy_wh\":"); out += String(s.wattHours, 8);
  out += F(",\"charge_ah\":"); out += String(s.ampHours, 8);
  out += F(",\"output_changes\":"); out += String(s.outputChanges);
  out += F(",\"mode_changes\":"); out += String(s.modeChanges);
  out += F(",\"gaps\":"); out += String(s.gaps);
  out += F(",\"voltage_v\":"); appendChannel(out, s.voltage, s);
  out += F(",\"current_a\":"); appendChannel(out, s.current, s);
  out += F(",\"power_w\":"); appendChannel(out, s.power, s);
  out += '}';
  return out;
}

inline void appendLimits(String& out, const riden::Snapshot& s) {
  if (s.protocolVersion != 8) {
    out += F("null");
    return;
  }
  out += F("{\"ovp_v\":"); out += String(s.ovpMv/1000.0, 3);
  out += F(",\"ocp_a\":"); out += String(s.ocpMa/1000.0, 3);
  out += F(",\"opp_w\":"); out += String(s.oppMw/1000.0, 3);
  out += F(",\"uvp_v\":"); out += String(s.uvpMv/1000.0, 3);
  out += F(",\"ucp_a\":"); out += String(s.ucpMa/1000.0, 3);
  out += F(",\"orp_raw\":"); out += s.orpRaw;
  out += F(",\"ucpt_raw\":"); out += s.ucptRaw;
  out += '}';
}
