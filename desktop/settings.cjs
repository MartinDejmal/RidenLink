'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const { normalizeHost, normalizeApiKey } = require('./network.cjs');

const FILENAME = 'riden-settings.json';
const MIN_WIDTH = 380;
const MIN_HEIGHT = 520;

function validBounds(input) {
  if (!input || typeof input !== 'object') return undefined;
  const { x, y, width, height } = input;
  if (![x, y, width, height].every(Number.isSafeInteger) || width < MIN_WIDTH || height < MIN_HEIGHT
      || !Number.isSafeInteger(x + width) || !Number.isSafeInteger(y + height)) return undefined;
  return { x, y, width, height };
}

function sanitizedSettings(input, recover) {
  const data = input && typeof input === 'object' ? input : {};
  let host = '';
  try { if (data.host) host = normalizeHost(data.host); }
  catch (error) { if (!recover) throw error; }
  const result = { host, demo: data.demo !== false, pinned: data.pinned === true };
  if (host && typeof data.encryptedKey === 'string' && data.encryptedKey.length <= 2048)
    result.encryptedKey = data.encryptedKey;
  const bounds = validBounds(data.bounds);
  if (bounds) result.bounds = bounds;
  return result;
}

function loadSettings(dir) {
  let input;
  try { input = JSON.parse(fs.readFileSync(path.join(dir, FILENAME), 'utf8')); }
  catch { return sanitizedSettings({}, true); }
  return sanitizedSettings(input, true);
}

function saveSettings(dir, settings) {
  const result = sanitizedSettings(settings, false);
  fs.mkdirSync(dir, { recursive: true });
  const target = path.join(dir, FILENAME);
  const temporary = path.join(dir, `.${FILENAME}.${randomUUID()}.tmp`);
  const descriptor = fs.openSync(temporary, 'wx', 0o600);
  let renamed = false;
  try {
    try {
      fs.writeFileSync(descriptor, JSON.stringify(result, null, 2) + '\n', 'utf8');
      fs.fsyncSync(descriptor);
    } finally { fs.closeSync(descriptor); }
    fs.renameSync(temporary, target);
    renamed = true;
  } finally { if (!renamed) fs.unlinkSync(temporary); }
  return result;
}

function secureAvailable(storage) {
  try {
    return storage.isEncryptionAvailable() && storage.getSelectedStorageBackend?.() !== 'basic_text';
  } catch { return false; }
}

function storedKey(settings, storage) {
  if (!settings.encryptedKey || !secureAvailable(storage)) return '';
  try {
    const data = JSON.parse(storage.decryptString(Buffer.from(settings.encryptedKey, 'base64')));
    return data.host === settings.host ? normalizeApiKey(data.apiKey) : '';
  } catch { return ''; }
}

function withStoredKey(settings, apiKey, storage) {
  const result = { ...settings };
  delete result.encryptedKey;
  if (apiKey && secureAvailable(storage)) {
    try {
      result.encryptedKey = storage.encryptString(JSON.stringify({ host: settings.host, apiKey })).toString('base64');
    } catch { /* The active key remains in memory. */ }
  }
  return result;
}

function connectionUpdate(current, oldKey, input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)
      || Object.keys(input).some(key => !['host', 'apiKey', 'demo'].includes(key))
      || typeof input.demo !== 'boolean' || typeof input.host !== 'string') throw new Error('Neplatné nastavení připojení.');
  const host = input.demo && !input.host.trim() ? '' : normalizeHost(input.host);
  const apiKey = Object.hasOwn(input, 'apiKey') ? normalizeApiKey(input.apiKey)
    : current.host === host ? oldKey : '';
  if (!host && apiKey) throw new Error('Pro API klíč zadejte adresu.');
  return { settings: { ...current, host, demo: input.demo }, apiKey };
}

function publicSettings(settings, apiKey) {
  return { host: settings.host, demo: settings.demo, pinned: settings.pinned, hasKey: Boolean(apiKey) };
}

function overlap(a0, a1, b0, b1) {
  return Math.max(0, Math.min(a1, b1) - Math.max(a0, b0));
}

function visibleBounds(bounds, workAreas) {
  const window = validBounds(bounds);
  if (!window || !Array.isArray(workAreas)) return undefined;
  const { x, y, width, height } = window;
  return workAreas.some(area => {
    if (!area || typeof area !== 'object') return false;
    const { x: left, y: top, width: areaWidth, height: areaHeight } = area;
    if (![left, top, areaWidth, areaHeight].every(Number.isFinite) || areaWidth <= 0 || areaHeight <= 0) return false;
    const right = left + areaWidth, bottom = top + areaHeight;
    return overlap(x, x + width, left, right) >= 240 && overlap(y, y + height, top, bottom) >= 180
      && overlap(y, y + 32, top, bottom) >= 24;
  }) ? window : undefined;
}

module.exports = { loadSettings, saveSettings, connectionUpdate, publicSettings, visibleBounds, storedKey, withStoredKey };
