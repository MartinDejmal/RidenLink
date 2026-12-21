"""Check that anonymous status completes while one real admin login is pending."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import time

import requests

from memory_live import lan_address, require, CheckFailed


def check(ip, version):
    base = f'http://{ip}'
    auth = base + '/api/v1/auth/'
    password = Path(os.environ['RIDEN_TEST_PASSWORD_FILE']).read_text('ascii').strip()

    def status():
        with requests.Session() as client:
            client.trust_env = False
            start = time.monotonic()
            response = client.get(base + '/api/v1/status', timeout=5, allow_redirects=False)
            end = time.monotonic()
            require(response.status_code == 200, 'Status unavailable')
            data = response.json()
            require(data.get('version') == version and data.get('model_raw') == 60062
                    and data.get('source') == 'uart' and data.get('valid') is True
                    and data['age_ms'] < 3000 and data['measurement']['output'] is False,
                    'Unexpected target, stale data or output not OFF')
            require('control' not in data, 'Anonymous request received write context')
            return start, end

    def delayed_read():
        time.sleep(0.2)
        return status()

    status()
    with requests.Session() as client, ThreadPoolExecutor(1) as pool:
        client.trust_env = False
        client.headers.update({'Connection': 'close', 'Origin': base})
        pending = pool.submit(delayed_read)
        start = time.monotonic()
        response = client.post(auth + 'login', json={'password': password}, timeout=8, allow_redirects=False)
        end = time.monotonic()
        require(response.status_code == 200, f'Login HTTP {response.status_code}')
        info = response.json()
        try:
            require(info.get('identity') == 'admin', 'Login did not grant admin session')
            sent, received = pending.result()
            print('Login ms', round(1000 * (end-start)), 'GET ms', round(1000 * (received-sent)))
            require(start < sent < received < end, 'Status did not complete during login')
        finally:
            result = client.post(auth + 'logout', headers={'X-CSRF-Token': info['csrf']},
                                 json={}, timeout=5, allow_redirects=False)
            require(result.status_code == 200, 'Logout not confirmed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', type=lan_address)
    parser.add_argument('version')
    args = parser.parse_args()
    try:
        check(args.ip, args.version)
    except CheckFailed as exc:
        parser.exit(1, f'FAIL: {exc}\n')
