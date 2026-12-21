'use strict';

const http = require('node:http');
const { isIPv4 } = require('node:net');

const API_PATHS = new Set(['status', 'system', 'measurement', 'protection', 'statistics', 'history', 'auth/session', 'capabilities', 'memories', 'memories/0', 'memories/1', 'memories/2', 'memories/3',
  'memories/4', 'memories/5', 'memories/6', 'memories/7', 'memories/8', 'memories/9']
  .map(name => '/api/v1/' + name));
const MAX_BYTES = 128 * 1024;
const TIMEOUT_MS = 1800;

function normalizeHost(input) {
  if (typeof input !== 'string') throw new TypeError('Zadejte privátní IPv4 adresu.');
  const host = input.trim();
  if (!isIPv4(host)) throw new Error('Zadejte privátní IPv4 adresu bez portu.');
  const [a, b] = host.split('.').map(Number);
  if (host === '127.0.0.1' || a === 10 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168)) return host;
  throw new Error('Adresa není v povolené privátní síti.');
}

function deviceBrowserUrl(settings) {
  if (!settings || settings.demo !== false || !settings.host) throw new Error('Nejprve připojte skutečné zařízení.');
  return `http://${normalizeHost(settings.host)}/`;
}

function normalizeApiKey(key) {
  if (typeof key !== 'string' || (key !== '' && !/^[A-Za-z0-9._~+/-]{1,256}={0,2}$/.test(key)))
    throw new Error('Neplatný formát API klíče.');
  return key;
}

function commandPath(input) {
  if (!input || typeof input !== 'object' || Array.isArray(input)) throw new Error('Neplatný příkaz.');
  const { action, epoch, revision, request_id, confirm, voltage_mv, current_ma } = input;
  const hasSetpoint = action === 'set' || action === 'on';
  const fields = ['action', 'epoch', 'revision', 'request_id', 'confirm'];
  if (hasSetpoint) fields.push('voltage_mv', 'current_ma');
  if (action === 'set' && Object.hasOwn(input, 'load')) fields.push('load');
  const uint = value => Number.isSafeInteger(value) && value >= 0 && value <= 0xffffffff;
  if (!['set', 'on', 'off', 'reconcile'].includes(action) || confirm !== true ||
      typeof epoch !== 'string' || !epoch || epoch.length > 128 ||
      !uint(revision) || !uint(request_id) || Object.keys(input).some(key => !fields.includes(key)) ||
      (hasSetpoint && (!uint(voltage_mv) || !uint(current_ma))))
    throw new Error('Neplatný příkaz nebo chybějící potvrzení.');
  if (Object.hasOwn(input, 'load')) {
    const { load } = input;
    const limits = ['max_voltage_mv', 'max_current_ma', 'max_power_mw'];
    if (!load || typeof load !== 'object' || Array.isArray(load) || Object.keys(load).length !== 3 ||
        limits.some(key => !Object.hasOwn(load, key) || !uint(load[key]) || !load[key]))
      throw new Error('Neplatné meze zátěže.');
    if (voltage_mv > load.max_voltage_mv || current_ma > load.max_current_ma ||
        BigInt(voltage_mv) * BigInt(current_ma) > BigInt(load.max_power_mw) * 1000n)
      throw new Error('Nastavení překračuje meze zátěže.');
  }
  return action === 'set' ? '/api/v1/setpoint' : '/api/v1/output';
}

function bankPath(id, input) {
  if (!Number.isInteger(id) || id < 0 || id > 9 || !input || typeof input !== 'object' || Array.isArray(input))
    throw new Error('Neplatná položka paměti.');
  const keys = ['ovp_mv', 'ocp_ma', 'opp_mw'];
  if (id) keys.unshift('voltage_mv', 'current_ma');
  const uint = value => Number.isSafeInteger(value) && value >= 0 && value <= 0xffffffff;
  const fields = ['confirm', 'epoch', 'revision', 'request_id', ...keys, ...keys.map(k => 'previous_' + k)];
  if (Object.keys(input).length !== fields.length || Object.keys(input).some(k => !fields.includes(k)) ||
      input.confirm !== true || typeof input.epoch !== 'string' || !input.epoch || input.epoch.length > 128 ||
      !uint(input.revision) || !uint(input.request_id) || keys.some(k => !uint(input[k]) || !uint(input['previous_' + k])))
    throw new Error('Neplatné hodnoty nebo potvrzení paměti.');
  return id ? '/api/v1/memories/' + id : '/api/v1/protection';
}
function putBank(connection, id, input, request = http.request) {
  const path = bankPath(id, input);
  if (!connection.apiKey) throw new ApiError(401, 'Je nutný API klíč.');
  return requestJson(connection, path, request, 8000, JSON.stringify(input));
}

class ApiError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

// Dependency injection is used by tests to target an isolated loopback fixture.
// Production never accepts the transport, port, headers or URL from renderer.
function getJson(connection, path, get = http.get, timeoutMs = TIMEOUT_MS) {
  if (!API_PATHS.has(path)) throw new ApiError(403, 'Nepovolená cesta API.');
  // Reserve time for one fresh GET inside the renderer deadline. A lost
  // command response must be reconciled by the operator, never retried.
  const started = performance.now();
  return requestJson(connection, path, get, Math.ceil(timeoutMs * 0.55)).catch(error => {
    const remaining = Math.floor(timeoutMs - (performance.now() - started));
    if (!(error instanceof TransportError) || remaining < 1) throw error;
    return requestJson(connection, path, get, remaining);
  });
}

class TransportError extends ApiError {}

function putCommand(connection, input, request = http.request, timeoutMs = TIMEOUT_MS) {
  const path = commandPath(input);
  if (!connection.apiKey) throw new ApiError(401, 'Pro ovládání je nutný API klíč.');
  return requestJson(connection, path, request, timeoutMs, JSON.stringify(input));
}

function requestJson(connection, path, send, timeoutMs, body) {
  const host = normalizeHost(connection.host);
  const apiKey = normalizeApiKey(connection.apiKey ?? '');
  const headers = { Accept: 'application/json', 'Cache-Control': 'no-cache' };
  if (apiKey) headers.Authorization = 'Bearer ' + apiKey;
  if (body !== undefined) {
    headers['Content-Type'] = 'application/json';
    headers['Content-Length'] = Buffer.byteLength(body);
  }
  return new Promise((resolve, reject) => {
    let settled = false;
    let timer;
    function finish(error, data) {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      if (error) reject(error);
      else resolve(data);
    }
    const request = send({
      hostname: host, family: 4, port: 80, path, agent: false,
      method: body === undefined ? 'GET' : 'PUT', headers,
    }, response => {
      const incomplete = () => finish(new TransportError(502, 'Neúplná odpověď API.'));
      response.on('aborted', incomplete);
      response.on('error', incomplete);
      function abort(error) {
        finish(error);
        response.destroy();
        request.destroy();
      }
      if (response.statusCode !== 200) {
        const code = response.statusCode;
        const rejected = code >= 400 && code < 500;
        abort(new ApiError(rejected ? code : 502, rejected ? 'API odmítlo požadavek (' + code + ').' : 'Neočekávaný stav HTTP.'));
        return;
      }
      const mime = response.headers['content-type']?.split(';')[0].trim().toLowerCase();
      if (mime !== 'application/json' || Number(response.headers['content-length']) > MAX_BYTES) {
        abort(new ApiError(502, 'Neočekávaný formát nebo velikost odpovědi.'));
        return;
      }
      const chunks = [];
      let size = 0;
      response.on('data', chunk => {
        size += chunk.length;
        if (size > MAX_BYTES) {
          abort(new ApiError(502, 'Odpověď API je příliš velká.'));
          return;
        }
        chunks.push(chunk);
      });
      response.on('end', () => {
        let data;
        try {
          const text = new TextDecoder('utf-8', { fatal: true }).decode(Buffer.concat(chunks));
          data = JSON.parse(text);
          if (!data || typeof data !== 'object' || Array.isArray(data)) throw new Error();
        } catch {
          finish(new ApiError(502, 'Neplatný JSON v odpovědi.'));
          return;
        }
        finish(null, data);
      });
    });
    request.on('error', () => finish(new TransportError(503, 'Spojení s RidenLinkem selhalo.')));
    if (body !== undefined) request.end(body);
    timer = setTimeout(() => {
      finish(new TransportError(503, 'Časový limit spojení vypršel.'));
      request.destroy();
    }, timeoutMs);
  });
}

module.exports = { API_PATHS, ApiError, normalizeHost, normalizeApiKey, getJson, putCommand, commandPath, deviceBrowserUrl, bankPath, putBank };
