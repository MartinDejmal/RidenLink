"""One opt-in live QA admin session, with bounded, verified cleanup."""
import ipaddress
import time

import requests


class AdminSession:
    def __init__(self, ip, password, cleanup_timeout=90):
        address = ipaddress.IPv4Address(ip)
        if not any(address in ipaddress.IPv4Network(net) for net in
                   ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")):
            raise ValueError("Expected RFC1918 IPv4 address")
        self.base = f"http://{address}"
        self.password = password
        self.cleanup_timeout = cleanup_timeout
        self.csrf = None
        self._cookie = None
        self._used = False
        self._client = requests.Session()
        self._client.trust_env = False
        self._client.headers.update({"Origin": self.base, "Connection": "close"})

    def request(self, method, endpoint, **kwargs):
        """Send exactly once; an uncertain result must be reconciled by the caller."""
        if endpoint.startswith('/') or '://' in endpoint or '..' in endpoint.split('/'):
            raise ValueError("Expected relative API endpoint")
        kwargs.setdefault('timeout', (3, 10))
        return self._client.request(method, self.base + '/api/v1/' + endpoint,
                                    allow_redirects=False, **kwargs)

    def get(self, endpoint):
        return self.request('GET', endpoint)

    def identity(self):
        result = self.get('auth/session')
        if result.status_code != 200:
            raise RuntimeError(f'Session: HTTP {result.status_code}')
        return result.json()

    def __enter__(self):
        if self._used:
            raise RuntimeError('AdminSession is single-use')
        self._used = True
        try:
            # Capture Set-Cookie even when the response body is interrupted or invalid.
            with self.request('POST', 'auth/login', json={'password': self.password}, stream=True) as response:
                self._cookie = self._client.cookies.get('riden_session')
                if response.status_code != 200:
                    raise RuntimeError(f'Login: HTTP {response.status_code}')
                info = response.json()
                if (not isinstance(info, dict) or info.get('identity') != 'admin' or
                        not info.get('csrf') or not self._cookie):
                    raise RuntimeError('Login identity, CSRF or cookie missing')
                self.csrf = info['csrf']
                self._client.headers['X-CSRF-Token'] = self.csrf
            return self
        except BaseException as error:
            self.__exit__(type(error), error, error.__traceback__)
            raise
        finally:
            self.password = None

    def _cleanup(self):
        if not self._cookie:
            return
        # Keep the original cookie on the wire even if logout clears the cookie jar.
        headers = {'Cookie': 'riden_session=' + self._cookie}
        deadline = time.monotonic() + self.cleanup_timeout
        logout_sent = False
        while True:
            try:
                result = self.request('GET', 'auth/session', headers=headers)
                if result.status_code == 200:
                    info = result.json()
                    if not isinstance(info, dict):
                        raise ValueError('Malformed session identity')
                    if (info.get('identity') in ('anonymous', 'invalid') and
                            info.get('authenticated') is False):
                        return
                    if info.get('identity') == 'admin' and info.get('csrf') and not logout_sent:
                        logout_sent = True
                        self.request('POST', 'auth/logout', headers={**headers, 'X-CSRF-Token': info['csrf']})
            except (requests.RequestException, ValueError):
                pass
            if time.monotonic() >= deadline:
                raise RuntimeError('Could not verify session logout within cleanup timeout')
            time.sleep(min(1, max(0, deadline - time.monotonic())))

    def __exit__(self, exc_type, exc, traceback):
        try:
            self._cleanup()
        except Exception as cleanup_error:
            if exc is None:
                raise
            exc.add_note(str(cleanup_error))
        finally:
            self._client.close()
            self._cookie = self.csrf = None
        return False
