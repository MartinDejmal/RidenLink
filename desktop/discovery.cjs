'use strict';

const mdns = require('multicast-dns');
const { networkInterfaces } = require('node:os');
const { getJson, normalizeHost } = require('./network.cjs');

const SERVICE = '_ridenlink._tcp.local';
const MAX_DEVICES = 24;
const SCAN_MS = 2200;
const normalizedName = name => typeof name === 'string' ? name.toLowerCase().replace(/\.$/, '') : '';

function privateAddress(value) {
  try { return value !== '127.0.0.1' && normalizeHost(value) === value; }
  catch { return false; }
}

function readTxt(values) {
  const result = Object.create(null);
  if (!Array.isArray(values)) return result;
  for (const data of values) {
    const text = Buffer.from(data).toString('utf8');
    const split = text.indexOf('=');
    if (split > 0) result[text.slice(0, split).toLowerCase()] = text.slice(split + 1);
  }
  return result;
}

// Keep records from each sender independent, including identical DNS-SD names.
function collect(packet, sender, devices, query) {
  if (!privateAddress(sender?.address) || sender.port !== 5353) return;
  const host = sender.address;
  const records = [...(packet.answers || []), ...(packet.additionals || [])];
  const ptrs = records.filter(record => record.type === 'PTR' && normalizedName(record.name) === SERVICE);
  for (const ptr of ptrs) {
    const name = normalizedName(ptr.data);
    if (!name.endsWith('.' + SERVICE)) continue;
    if (!ptr.ttl) {
      if (devices.get(host)?.name === name) devices.delete(host);
      continue;
    }
    if (devices.size >= MAX_DEVICES || devices.has(host)) continue;
    devices.set(host, { host, name });
    query([{ name, type: 'SRV' }, { name, type: 'TXT' }]);
  }
  const device = devices.get(host);
  if (!device) return;
  for (const record of records) {
    if (normalizedName(record.name) !== device.name) continue;
    if (record.type === 'SRV') {
      if (!record.ttl || record.data?.port !== 80) { delete device.target; continue; }
      const target = normalizedName(record.data.target);
      if (/^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.local$/.test(target)) device.target = target;
      else delete device.target;
    }
    if (record.type === 'TXT') device.txt = record.ttl ? readTxt(record.data) : null;
  }
}

function isCandidate(device) {
  return privateAddress(device.host) && !!device.target && device.txt?.api === '1' &&
    device.txt.model === 'RD6006' && /^\d+\.\d+\.\d+(?:-[a-zA-Z0-9.-]+)?$/.test(device.txt.version || '');
}

async function verifyDevice(device, read = getJson) {
  if (!isCandidate(device)) return null;
  try {
    // Only the private IPv4 sender address is probed, without stored credentials.
    const system = await read({ host: device.host, apiKey: '' }, '/api/v1/system');
    if (!system || system.local_demo || system.source !== 'uart' || system.model_raw !== 60062 || system.ip !== device.host ||
        typeof system.boot_id !== 'string' || !system.boot_id ||
        normalizedName(system.hostname + '.local') !== device.target ||
        system.version !== device.txt.version || typeof system.mac !== 'string' ||
        !/^(?:[0-9a-f]{2}:){5}[0-9a-f]{2}$/i.test(system.mac)) return null;
    return { host: device.host, hostname: system.hostname, mac: system.mac.toUpperCase(),
      version: system.version, model: device.txt.model };
  } catch { return null; }
}

function privateInterfaces(interfaces) {
  const addresses = new Set();
  for (const entries of Object.values(interfaces)) {
    for (const entry of entries || []) {
      if (!entry.internal && (entry.family === 'IPv4' || entry.family === 4) &&
          privateAddress(entry.address)) addresses.add(entry.address);
    }
  }
  return [...addresses];
}

function scanInterface(create, scanMs, options) {
  return new Promise((resolve, reject) => {
    const devices = new Map();
    const socket = create(options);
    let done = false;
    let timer, retry;
    function finish(error) {
      if (done) return;
      done = true;
      clearTimeout(timer);
      clearTimeout(retry);
      socket.removeListener('response', onResponse);
      try { socket.destroy(); } catch { /* Bind may have failed. */ }
      if (error) reject(error);
      else resolve([...devices.values()].filter(isCandidate));
    }
    function query(questions) {
      if (!done) socket.query(questions, error => { if (error) finish(error); });
    }
    function find() { query([{ name: SERVICE, type: 'PTR' }]); }
    function onResponse(packet, sender) { if (!done) collect(packet, sender, devices, query); }
    socket.on('error', finish);
    socket.on('response', onResponse);
    socket.once('ready', find);
    timer = setTimeout(finish, scanMs);
    retry = setTimeout(find, Math.floor(scanMs / 2));
  });
}

async function scan(create = mdns, scanMs = SCAN_MS, interfaces = networkInterfaces()) {
  const addresses = privateInterfaces(interfaces);
  if (!addresses.length) return [];
  async function attempt(bind) {
    const sockets = addresses.map(address => scanInterface(create, scanMs, {
      type: 'udp4', interface: address, ...(bind ? { bind } : {}),
    }));
    const results = await Promise.allSettled(sockets);
    const candidates = new Map();
    for (const result of results) {
      if (result.status !== 'fulfilled') continue;
      for (const device of result.value) candidates.set(device.host, device);
    }
    return { candidates: [...candidates.values()].slice(0, MAX_DEVICES), results };
  }
  // Binding to the wildcard address while selecting an explicit multicast
  // interface works across Windows adapters, even when the default route is elsewhere.
  const first = await attempt('0.0.0.0');
  if (first.candidates.length) return first.candidates;
  // Some platforms use an interface-specific bind more reliably.
  const fallback = await attempt();
  if (fallback.results.every(result => result.status === 'rejected') &&
      first.results.every(result => result.status === 'rejected')) throw fallback.results[0].reason;
  return fallback.candidates;
}

async function discoverDevices() {
  const candidates = await scan();
  // Limit concurrent requests, independent of how many devices advertise.
  const verified = [];
  for (let i = 0; i < candidates.length; i += 4) {
    const results = await Promise.all(candidates.slice(i, i + 4).map(device => verifyDevice(device)));
    verified.push(...results.filter(Boolean));
  }
  return verified.sort((a, b) => a.hostname.localeCompare(b.hostname) || a.mac.localeCompare(b.mac) || a.host.localeCompare(b.host));
}

module.exports = { collect, scan, verifyDevice, discoverDevices };
