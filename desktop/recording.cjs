'use strict';

const fs = require('node:fs');

const fields = ['voltage_v', 'current_a', 'power_w', 'set_voltage_v', 'set_current_a'];
const header = ['timestamp_utc', 'record_type', 'source', 'local_demo', 'sequence', 'reason', ...fields].join(';') + '\n';
const sources = new Set(['uart', 'simulator', 'disabled']);
const gapReasons = new Set(['invalid_sample', 'unavailable', 'source_changed', 'restart', 'acquisition_error', 'sample_gap']);
const stopReasons = new Set(['user_stop', 'connection_changed', 'window_closed']);
const counter = value => Number.isSafeInteger(value) && value >= 0;

// A fresh file is created only after the user picks a path. There is no
// overwrite or append to unknown CSV content from a previous target/session.
class Recording {
  constructor(file, localDemo, now = Date.now) {
    this.localDemo = localDemo;
    this.now = now;
    this.fd = fs.openSync(file, 'wx', 0o600);
    this.last = null;
    this.inGap = false;
    try { this.write(header); }
    catch (error) { fs.closeSync(this.fd); this.fd = null; throw error; }
  }
  write(text) {
    if (fs.writeSync(this.fd, text, null, 'utf8') !== Buffer.byteLength(text)) throw new Error('Zápis CSV se nezdařil.');
  }
  row(time, kind, source, sequence, reason, values = []) {
    this.write([new Date(time).toISOString(), kind, source, this.localDemo ? 'true' : 'false', sequence, reason,
      ...fields.map((_, index) => values[index] ?? '')].join(';') + '\n');
  }
  gap(reason, now = this.now(), source = this.last?.source || 'unknown') {
    if (!gapReasons.has(reason)) throw new Error('Neplatný důvod výpadku.');
    if (this.inGap) return;
    this.row(now, 'gap', sources.has(source) ? source : 'unknown', '', reason);
    this.inGap = true;
  }
  observe(status, now = this.now()) {
    const source = status?.source;
    const sample = status?.measurement;
    if (!['uart', 'simulator'].includes(source) || status.valid !== true || !counter(status.age_ms)
        || status.age_ms >= 3000 || !counter(status.sequence) || !sample
        || !fields.every(key => typeof sample[key] === 'number' && Number.isFinite(sample[key]))
        || (this.localDemo && source !== 'simulator')) {
      this.gap('invalid_sample', now, source);
      return;
    }
    const time = now - status.age_ms;
    const previous = this.last;
    const changed = previous && source !== previous.source;
    const restarted = previous && !changed && ((counter(status.uptime_s) && counter(previous.uptime) && status.uptime_s < previous.uptime)
      || status.sequence < previous.sequence);
    if (changed) this.gap('source_changed', now, source);
    else if (restarted) this.gap('restart', now, source);
    else if (previous && counter(status.failures) && counter(previous.failures) && status.failures > previous.failures)
      this.gap('acquisition_error', now, source);
    if (previous && !changed && !restarted && status.sequence === previous.sequence) return;
    if (previous && (time - previous.time > 5000 || time < previous.time)) this.gap('sample_gap', now, source);
    this.row(time, 'sample', source, status.sequence, '', fields.map(key => sample[key]));
    this.last = { source, sequence: status.sequence, time, uptime: status.uptime_s, failures: status.failures };
    this.inGap = false;
  }
  close(reason) {
    if (this.fd === null) return;
    try {
      if (stopReasons.has(reason)) this.row(this.now(), 'end', this.last?.source || 'unknown', '', reason);
      fs.fsyncSync(this.fd);
    } finally { fs.closeSync(this.fd); this.fd = null; }
  }
}

module.exports = { Recording };
