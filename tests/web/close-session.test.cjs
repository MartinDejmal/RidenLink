const {test} = require('node:test');
const assert = require('node:assert/strict');
const closeSession = require('./close-session.cjs');

const origin = 'http://192.168.1.1';
const admin = {identity: 'admin', authenticated: true, csrf: 'fixture-csrf'};
const invalid = {identity: 'invalid', authenticated: false};
function fixture(replies, timeout = 10000) {
  const calls = [];
  let time = 0;
  const request = async (url, options) => {
    calls.push([options.method, new URL(url).pathname]);
    assert.equal(options.headers.Cookie, 'riden_session=fixture');
    assert.equal(options.headers.Origin, origin);
    assert.equal(options.redirect, 'manual');
    if (options.method === 'POST') assert.equal(options.headers['X-CSRF-Token'], admin.csrf);
    const reply = replies.shift();
    if (reply instanceof Error) throw reply;
    return new Response(JSON.stringify(reply));
  };
  return {calls, run: () => closeSession(origin, 'fixture', {request, timeout,
      now: () => time, wait: async ms => { time += ms; }})};
}

test('outage and lost logout response reconciled without repeating POST', async () => {
  const f = fixture([new Error('offline'), admin, new Error('lost response'), invalid]);
  await f.run();
  assert.deepEqual(f.calls, [['GET', '/api/v1/auth/session'], ['GET', '/api/v1/auth/session'],
    ['POST', '/api/v1/auth/logout'], ['GET', '/api/v1/auth/session']]);
});

test('invalidated cookie requires no logout after restart or UI logout', async () => {
  const f = fixture([invalid]);
  await f.run();
  assert.equal(f.calls.length, 1);
});

test('unverified cleanup fails instead of blindly resending logout', async () => {
  const f = fixture([admin, new Error('lost response'), admin], 1000);
  await assert.rejects(f.run(), /Could not verify session logout/);
  assert.equal(f.calls.filter(([method]) => method === 'POST').length, 1);
});
