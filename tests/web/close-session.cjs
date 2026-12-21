'use strict';

// Only the original session cookie is used. Recovery probes are GETs, and
// the cleanup POST is sent once, with its result verified against that cookie.
module.exports = async function closeSession(origin, cookie, {
  request = fetch, timeout = 90000, now = Date.now,
  wait = ms => new Promise(resolve => setTimeout(resolve, ms))
} = {}) {
  if (!cookie) return;
  const headers = {Cookie: 'riden_session=' + cookie, Origin: origin};
  const deadline = now() + timeout;
  let logoutSent = false;
  async function send(method, route, extra = {}) {
    return request(origin + '/api/v1/auth/' + route, {
      method, headers: {...headers, ...extra}, redirect: 'manual', signal: AbortSignal.timeout(10000)
    });
  }
  do {
    try {
      const response = await send('GET', 'session');
      if (response.status === 200) {
        const info = await response.json();
        if (['anonymous', 'invalid'].includes(info.identity) && info.authenticated === false) return;
        if (info.identity === 'admin' && info.csrf && !logoutSent) {
          logoutSent = true;
          const logout = await send('POST', 'logout', {'X-CSRF-Token': info.csrf});
          await logout.text();
        }
      } else {
        await response.text();
      }
    } catch (_) {
      // Wi-Fi may be unavailable, or the logout response may have been lost.
      // The next probe reconciles the result without sending another POST.
    }
    if (now() >= deadline) break;
    await wait(Math.min(1000, deadline - now()));
  } while (true);
  throw new Error('Could not verify session logout within cleanup timeout');
};
