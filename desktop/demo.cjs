'use strict';

const { API_PATHS, commandPath } = require('./network.cjs');
const fields = ['voltage_v', 'current_a', 'power_w'];
const rounded = value => Math.round(value * 1000) / 1000;

// Deliberately local simulated data. No network operations are made in this class.
class Demo {
  constructor(now = () => performance.now()) {
    this.now = now;
    this.control = { epoch: require('node:crypto').randomUUID(), revision: 1,
      request_id: 1, setpoint: true, profile_set: true, output: true, enable: true, verified: false, uncertain: false,
      max_voltage_mv: 12000, max_current_ma: 2000, max_power_mw: 10000 };
    this.mv = 5000;
    this.ma = 500;
    this.output = false;
    this.outputMs = this.changes = this.modeChanges = 0;
    this.start = now();
    this.history = [];
    this.count = 0;
    this.gaps = 0;
    this.covered = 0;
    this.channels = Object.fromEntries(fields.map(key => [key, { min: Infinity, max: -Infinity, integral: 0 }]));
  }
  command(input) {
    const c = this.control;
    if (!input || input.epoch !== c.epoch || input.revision !== c.revision || input.request_id !== c.request_id)
      throw new Error('Stav se změnil. Obnovte náhled.');
    const { action, voltage_mv: mv, current_ma: ma } = input;
    commandPath(input);
    if (action === 'set') {
      if (this.output || !Number.isInteger(mv) || !Number.isInteger(ma) || mv < 0 || ma < 0 ||
          mv % 10 || mv > c.max_voltage_mv || ma > c.max_current_ma || mv * ma > c.max_power_mw * 1000)
        throw new Error('Vypněte výstup a zkontrolujte rozsah, krok a výkon.');
      this.mv = mv;
      this.ma = ma;
      c.verified = true;
    } else if (action !== 'reconcile') {
      if (action === 'on' && (!c.verified || !this.mv || !this.ma || this.output || mv !== this.mv || ma !== this.ma))
        throw new Error('Nejdřív ověřte nenulové nastavení při vypnutém výstupu.');
      if (this.output !== (action === 'on')) this.changes++;
      this.output = action === 'on';
      c.verified = false;
    }
    c.revision++;
    c.request_id++;
    this.sample(true);
    return this.get('/api/v1/status');
  }
  sample(force = false) {
    const time = Math.floor((this.now() - this.start));
    const previous = this.history.at(-1);
    if (!force && previous && time - previous.time < 1000) return previous;
    const resistance = 18 + .4 * Math.sin(time / 4300);
    const current_a = this.output ? rounded(Math.min(this.ma, this.mv / resistance) / 1000) : 0;
    const voltage_v = this.output ? rounded(Math.min(this.mv, this.ma * resistance) / 1000) : 0;
    const mode = this.output && this.ma * resistance < this.mv ? 'CC' : 'CV';
    if (previous && previous.mode !== mode) this.modeChanges++;
    const sample = { time, mode, output: this.output, voltage_v, current_a, power_w: rounded(voltage_v * current_a) };
    const delta = previous ? time - previous.time : 0;
    if (delta > 3000) this.gaps++;
    else {
      this.covered += delta;
      if (previous?.output) this.outputMs += delta;
    }
    for (const key of fields) {
      const channel = this.channels[key];
      channel.min = Math.min(channel.min, sample[key]);
      channel.max = Math.max(channel.max, sample[key]);
      if (previous && delta <= 3000) channel.integral += (force ? previous[key] : (sample[key] + previous[key]) / 2) * delta;
    }
    this.history.push(sample);
    if (this.history.length > 60) this.history.shift();
    this.count++;
    return sample;
  }
  get(path) {
    if (!API_PATHS.has(path)) throw new Error('Nepovolená cesta API.');
    if (path === '/api/v1/capabilities') return { source:'simulator', local_demo:true, read_only:false,
      setpoint:true, output:true, enable:true, memory_read:true, memory:false, memory_write:false,
      history_capacity:60, statistics:true, diagnostics:true };
    if (path === '/api/v1/memories' || path.startsWith('/api/v1/memories/')) {
      const memories = Array.from({length:10}, (_, id) => ({ id,
        voltage_mv: 1000 * (id + 1), current_ma: 100 * (id + 1),
        ovp_mv: 12000, ocp_ma: 2000, opp_mw: 10000 }));
      return { source:'simulator', local_demo:true, valid:true,
        ...(path === '/api/v1/memories' ? { memories } : { memory: memories[Number(path.at(-1))] }) };
    }
    if (path === '/api/v1/auth/session') return { identity:'write', authenticated:true, can_write:true, can_manage:false, default_password:false, storage_ready:true, id:'demo' };
    const sample = this.sample();
    const now = this.now() - this.start;
    const source = 'simulator';
    const metadata = { source, local_demo: true };
    if (path === '/api/v1/history') return { ...metadata, samples: this.history.map(({ time, mode, output, ...values }) => ({ age_ms: Math.max(0, Math.round(now - time)), ...values })) };
    if (path === '/api/v1/statistics') {
      const channels = Object.fromEntries(fields.map(key => {
        const { min, max, integral } = this.channels[key];
        return [key, { min, max, avg: this.covered ? integral / this.covered : null }];
      }));
      return { ...metadata, samples: this.count, covered_ms: this.covered, output_ms: this.outputMs, gaps: this.gaps,
        energy_wh: this.channels.power_w.integral / 3600000, charge_ah: this.channels.current_a.integral / 3600000,
        output_changes: this.changes, mode_changes: this.modeChanges, ...channels };
    }
    const live = { ...metadata, version: 'desktop-demo-' + require('./package.json').version, valid: true, age_ms: Math.max(0, Math.round(now - sample.time)),
      sequence: this.count, uptime_s: Math.floor(now / 1000), failures: 0, poll_error: 0, exception: 0,
      model_raw: 6006, protocol_raw: 8, firmware_raw: null, rssi_dbm: null,
      heap_free: null, heap_min: null, ota_ready: null, ota_space: null };
    if (path === '/api/v1/protection') return { ...live, protection: 0, limits: null };
    const { time, ...values } = sample;
    const measurement = { ...values, set_voltage_v: this.mv / 1000, set_current_a: this.ma / 1000, input_v: 36,
      temperature_c: 26.4, external_temperature_c: null, protection: 0 };
    return { ...live, control: { ...this.control }, measurement };
  }
}

module.exports = { Demo };
