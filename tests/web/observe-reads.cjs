'use strict';

// Log only known GET paths, never headers, query strings, bodies or device addresses.
const reads = new Set(['status', 'system', 'statistics', 'memories', 'auth/session', 'auth/keys']
  .map(name => '/api/v1/' + name));

module.exports = function observeReads(origin, log = console.log) {
  const active = new Map(), interrupted = new Map();
  let start;
  return ({method, params: p}) => {
    if (!method.startsWith('Network.') || !p?.requestId) return;
    const id = p.requestId;
    if (method === 'Network.requestWillBeSent') {
      active.delete(id);
      const url = new URL(p.request.url);
      if (p.request.method === 'GET' && url.origin === origin && reads.has(url.pathname)) {
        start ??= p.timestamp;
        active.set(id, {path: url.pathname, sent: p.timestamp});
      }
      return;
    }
    const request = active.get(id);
    if (!request) return;
    const {path, sent} = request;
    if (method === 'Network.responseReceived') request.status = p.response.status;
    if (method !== 'Network.loadingFinished' && method !== 'Network.loadingFailed') return;
    active.delete(id);
    const ms = seconds => Math.round(seconds * 1000);
    if (method === 'Network.loadingFailed' || request.status >= 400) {
      if (!interrupted.has(path)) interrupted.set(path, p.timestamp);
      log('read failed', path, ms(p.timestamp - start), ms(p.timestamp - sent),
          request.status ?? 'no-headers', p.errorText ?? 'HTTP');
    } else if (request.status >= 200 && request.status < 300 && interrupted.has(path)
               && sent >= interrupted.get(path)) {
      log('read recovered', path, ms(p.timestamp - interrupted.get(path)));
      interrupted.delete(path);
    }
  };
};
