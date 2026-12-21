"""Live acceptance for authentication only; never sends a device command."""
import argparse
import ipaddress
import os
from pathlib import Path
import re
import secrets
import sys
import time

import requests

ROOT = Path(__file__).resolve().parents[2]
PUBLIC = ('status', 'measurement', 'protection', 'statistics', 'history', 'system', 'capabilities')
ALLOWED = {('GET', '/'), ('GET', '/api/v1/status?panel=1'), *(('GET', '/api/v1/' + name) for name in PUBLIC),
           ('GET', '/api/v1/auth/session'), ('POST', '/api/v1/auth/login'),
           ('POST', '/api/v1/auth/logout'), ('GET', '/api/v1/auth/keys'),
           ('POST', '/api/v1/auth/keys'), ('DELETE', '/api/v1/auth/keys'),
           ('POST', '/api/v1/auth/password')}
AUTH = '/api/v1/auth/'


class Failure(Exception):
    pass


def require(condition, label):
    if not condition:
        raise Failure(label)


def request(client, base, method, path, expected, **kwargs):
    require((method, path) in ALLOWED, 'HTTP route forbidden by test')
    # The password route may only be probed with an empty body to test rejection.
    if path == AUTH + 'password':
        require(kwargs.get('json') == {} and expected in (401, 403), 'Password change forbidden by test')
    try:
        kwargs.setdefault('headers', {})['Connection'] = 'close'
        response = client.request(method, base + path, timeout=15, allow_redirects=False, **kwargs)
    except requests.RequestException:
        raise Failure(f'{method} {path}: transport error') from None
    require(response.status_code == expected,
            f'{method} {path}: HTTP {response.status_code}, expected {expected}')
    if path.startswith(AUTH) or expected == 200:
        require('no-store' in response.headers.get('Cache-Control', ''), f'{path}: cache policy')
    if path == '/':
        return response
    try:
        document = response.json()
    except ValueError:
        raise Failure(f'{path}: malformed JSON') from None
    require(isinstance(document, dict), f'{path}: expected JSON object')
    if expected >= 400:
        require(isinstance(document.get('error'), str), f'{path}: missing error code')
    return document


def verify_identity(document, kind):
    require(document.get('identity') == kind, f'Identity expected {kind}')
    require(document.get('authenticated') is (kind in ('read', 'write', 'admin')), 'Authentication flag')
    require(document.get('can_write') is (kind in ('write', 'admin')), 'Write permission')
    require(document.get('can_manage') is (kind == 'admin'), 'Management permission')
    require(document.get('storage_ready') is True, 'Access storage not ready')
    require(isinstance(document.get('default_password'), bool), 'Default password flag')
    identity = document.get('id', '')
    if kind in ('read', 'write', 'admin'):
        require(isinstance(identity, str) and re.fullmatch('[0-9a-f]{16}', identity), 'Identity identifier format')
    else:
        require(identity == '', 'Unexpected identifier')
    if kind != 'admin':
        require('csrf' not in document, 'Unexpected CSRF token')


def check_public(get, version, kind):
    get('GET', '/', 200)
    if version.startswith('0.7.0') or version in ('0.6.0-rc5', '0.6.0'):
        panel = get('GET', '/api/v1/status?panel=1', 200)
        verify_identity(panel['session'], kind)
        if kind not in ('write', 'admin'):
            require('control' not in panel, 'Reader sees panel control context')
        if kind == 'admin':
            require(len(panel['session'].get('csrf', '')) == 64, 'Missing panel CSRF')
    for name in PUBLIC:
        document = get('GET', '/api/v1/' + name, 200)
        if name == 'capabilities':
            require(document.get('version') == version, 'Unexpected firmware version')
            if kind not in ('write', 'admin'):
                require(document.get('read_only') is True, 'Read-only capability missing')
                require(all(document.get(key) is False for key in ('setpoint', 'output', 'memory')),
                        'Reader advertises write capability')
                require(document.get('enable', False) is False, 'Reader advertises enable capability')
            else:
                if version.endswith(('rc2a','rc2a.1')):
                    require(document.get('setpoint') is False, 'rc2a advertises U/I')
                if version.endswith(('rc2a', 'rc2a.1', 'rc2b')):
                    require(document.get('enable', False) is False, 'Early build advertises ON')
                if version.endswith('rc2b'):
                    require(document.get('output') is False, 'rc2b advertises output')
        if name == 'status' and kind not in ('write', 'admin'):
            require('control' not in document, 'Reader sees control context')


def exercise(base, version, password, session_factory=requests.Session, pause=time.sleep):
    names = {scope: 'rc2qa-' + secrets.token_hex(6) + '-' + scope for scope in ('read', 'write')}
    with session_factory() as anonymous, session_factory() as browser:
        anonymous.trust_env = browser.trust_env = False

        def public(method, path, status, **kwargs):
            return request(anonymous, base, method, path, status, **kwargs)

        def web(method, path, status, **kwargs):
            return request(browser, base, method, path, status, **kwargs)

        def deny_management(client, headers, expected):
            for method, route in [('GET', 'keys'), ('POST', 'keys'), ('DELETE', 'keys'),
                                  ('POST', 'password'), ('POST', 'logout')]:
                payload = {} if method != 'GET' else None
                client(method, AUTH + route, expected, headers=headers,
                       **({'json': payload} if payload is not None else {}))

        verify_identity(public('GET', AUTH + 'session', 200), 'anonymous')
        check_public(public, version, 'anonymous')
        deny_management(public, {}, 401)
        bogus = {'Authorization': 'Bearer ' + secrets.token_hex(32)}
        verify_identity(public('GET', AUTH + 'session', 200, headers=bogus), 'invalid')
        deny_management(public, bogus, 401)
        public('POST', AUTH + 'login', 403, json={})
        public('POST', AUTH + 'login', 403, json={}, headers={'Origin': 'http://example.invalid'})
        pause(3.1)  # Previous run may just have attempted a login.
        login = web('POST', AUTH + 'login', 200, json={'password': password}, headers={'Origin': base})
        verify_identity(login, 'admin')
        token = login.get('csrf')
        require(isinstance(token, str) and re.fullmatch('[0-9a-f]{64}', token), 'Login CSRF format')
        headers = {'Origin': base, 'X-CSRF-Token': token}
        failure = None
        cleanup_failed = False
        try:
            cookie = next((item for item in browser.cookies if item.name == 'riden_session'), None)
            require(cookie is not None, 'Session cookie missing')
            require(cookie.has_nonstandard_attr('HttpOnly') and cookie.get_nonstandard_attr('SameSite') == 'Strict',
                    'Session cookie attributes')
            require(cookie.path == '/' and cookie.expires is not None, 'Session cookie lifetime')
            verify_identity(web('GET', AUTH + 'session', 200), 'admin')
            check_public(web, version, 'admin')
            # Refuse even a valid session when a web mutation lacks origin or CSRF.
            for bad_headers in ({}, {'Origin': base},
                                {'X-CSRF-Token': token},
                                {'Origin': base, 'X-CSRF-Token': '0' * 64},
                                {'Origin': 'http://example.invalid', 'X-CSRF-Token': token},
                                {**headers, 'Host': 'example.invalid', 'Cookie': 'riden_session=' + cookie.value}):
                for method, route in [('POST', 'keys'), ('DELETE', 'keys'), ('POST', 'logout')]:
                    web(method, AUTH + route, 403, headers=bad_headers, json={})
            before = web('GET', AUTH + 'keys', 200)['keys']
            require(len(before) <= 6, 'Two free API key slots required')
            for scope, name in names.items():
                created = web('POST', AUTH + 'keys', 201, headers=headers, json={'name': name, 'scope': scope})
                key = created.get('key')
                key_id = created.get('id')
                require(created.get('name') == name and created.get('scope') == scope, 'Created key metadata')
                require(isinstance(key, str) and re.fullmatch('[0-9a-f]{64}', key), 'API secret format')
                require(isinstance(key_id, str) and re.fullmatch('[0-9a-f]{16}', key_id), 'Key identifier format')
                listed = web('GET', AUTH + 'keys', 200)['keys']
                require(all(set(item) == {'id', 'name', 'scope'} for item in listed), 'Key list exposes an unexpected field')
                require({'id': key_id, 'name': name, 'scope': scope} in listed, 'Created key not listed')
                bearer = {'Authorization': 'Bearer ' + key}

                def api(method, path, status, **kwargs):
                    supplied = kwargs.pop('headers', {})
                    return public(method, path, status, headers={**supplied, **bearer}, **kwargs)

                verified = api('GET', AUTH + 'session', 200)
                verify_identity(verified, scope)
                require(verified['id'] == key_id, 'API key identity identifier mismatch')
                check_public(api, version, scope)
                deny_management(api, headers, 403)
                api('POST', AUTH + 'login', 403, headers={'Origin': base}, json={})
                # Real admin cookie plus real API key must never combine privileges.
                verify_identity(web('GET', AUTH + 'session', 200, headers=bearer), 'invalid')
                web('GET', AUTH + 'keys', 401, headers=bearer)
                web('DELETE', AUTH + 'keys', 200, headers=headers, json={'id': key_id})
                verify_identity(api('GET', AUTH + 'session', 200), 'invalid')
                check_public(api, version, 'invalid')
                deny_management(api, {}, 401)
            require(web('GET', AUTH + 'keys', 200)['keys'] == before, 'Existing key inventory changed')
        except Exception as exc:
            # No exception/body/credentials from a library are printed.
            failure = exc if isinstance(exc, Failure) else Failure('Unexpected response or client failure')
        finally:
            # Recover a created key even if its POST response was lost. Never delete existing names.
            try:
                listed = web('GET', AUTH + 'keys', 200)['keys']
                for item in listed:
                    if item.get('name') in names.values():
                        web('DELETE', AUTH + 'keys', 200, headers=headers, json={'id': item['id']})
            except Exception:
                cleanup_failed = True
            try:
                cookie = browser.cookies.get('riden_session')
                web('POST', AUTH + 'logout', 200, headers=headers)
                verify_identity(web('GET', AUTH + 'session', 200), 'anonymous')
                verify_identity(public('GET', AUTH + 'session', 200,
                                       headers={'Cookie': 'riden_session=' + cookie}), 'invalid')
            except Exception:
                cleanup_failed = True
        if cleanup_failed:
            # Unique key names are public metadata and safe to show for manual cleanup.
            raise Failure('Cleanup incomplete; check test keys named ' + ', '.join(names.values()))
        if failure:
            raise failure


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', type=ipaddress.IPv4Address)
    parser.add_argument('version', choices=['0.6.0-rc2a.1', '0.6.0-rc2a', '0.6.0-rc2b', '0.6.0-rc2c', '0.6.0-rc2', '0.6.0-rc3', '0.6.0-rc4', '0.6.0-rc5', '0.6.0', '0.7.0-rc1', '0.7.0-rc2', '0.7.0'])
    args = parser.parse_args()
    if not args.ip.is_private or args.ip.is_loopback or args.ip.is_unspecified:
        parser.error('Expected private LAN IPv4 address')
    try:
        password = Path(os.environ.get('RIDEN_TEST_PASSWORD_FILE', ROOT / 'local/admin-password.txt')).read_text(encoding='utf-8').rstrip('\r\n')
        require(bool(password), 'Empty local/admin-password.txt')
        exercise('http://' + str(args.ip), args.version, password)
    except OSError:
        sys.exit('FAIL: Cannot read local/admin-password.txt or transport unavailable')
    except Failure as exc:
        sys.exit('FAIL: ' + str(exc))
    print('PASS: public GET, login, administration, key scopes, CSRF, revocation and logout')


if __name__ == '__main__':
    main()
