const test = require('node:test');
const assert = require('node:assert/strict');
const observe = require('./observe-reads.cjs');

test('only a new complete read of the same endpoint ends an interruption', () => {
  const events = [];
  const track = observe('http://example.test', (...args) => events.push(args));
  const emit = (method, timestamp, requestId, params = {}) =>
    track({method: 'Network.' + method, params: {timestamp, requestId, ...params}});
  function get(id, t, path = 'status') {
    emit('requestWillBeSent', t, id, {request: {method: 'GET', url: 'http://example.test/api/v1/' + path + '?key=private'}});
  }
  function finish(id, t, status = 200) {
    emit('responseReceived', t, id, {response: {status}});
    emit('loadingFinished', t, id);
  }
  get('a', 1);
  get('b', 1);
  emit('loadingFailed', 1.25, 'a', {errorText: 'net::ERR_NO_BUFFER_SPACE'});
  finish('b', 2);
  get('c', 3, 'auth/session');
  finish('c', 3.5);
  get('d', 4);
  finish('d', 4.5, 503);
  get('e', 5);
  finish('e', 5.25);
  assert.deepEqual(events, [
    ['read failed', '/api/v1/status', 250, 250, 'no-headers', 'net::ERR_NO_BUFFER_SPACE'],
    ['read failed', '/api/v1/status', 3500, 500, 503, 'HTTP'],
    ['read recovered', '/api/v1/status', 4000]
  ]);
});
