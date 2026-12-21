"""Read-only acceptance test after a clean boot with RD6006 output off throughout."""
import argparse
import ipaddress
import json
from pathlib import Path
import sys
import time
import requests

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from web_bundle import render_web
sys.path.insert(0, str(ROOT / 'mcp'))
from riden_tools import Backend, call


def check(ip, version):
    base = 'http://' + str(ip)
    public = version.startswith(('0.8.', '0.7.0', '0.6.0-rc2', '0.6.0-rc3', '0.6.0-rc4', '0.6.0-rc5')) or version == '0.6.0'
    auth = None if public else json.loads((ROOT / 'local/access.json').read_text())
    with requests.Session() as session:
        session.trust_env = False
        session.headers['Connection'] = 'close'

        def get(path, login=True):
            credentials = (auth['user'], auth['password']) if login and not public else None
            response = session.get(base + path, auth=credentials, timeout=5, allow_redirects=False)
            assert response.status_code == (200 if login or public else 401), path
            if login or public:
                assert 'no-store' in response.headers['Cache-Control']
                return response

        def api(name):
            return get('/api/v1/' + name).json()

        get('/', False)
        for key in ('status', 'measurement', 'protection', 'statistics', 'history', 'system'):
            get('/api/v1/' + key, False)
        if version == '0.5.0' or version.startswith(('0.6.', '0.7.', '0.8.')):
            get('/api/v1/capabilities', False)
            caps = api('capabilities')
            assert caps['version'] == version and caps['source'] == 'uart'
            assert caps['read_only'] is True and caps['history_capacity'] == 60
            assert all(caps[k] is False for k in ('setpoint', 'output', 'memory'))
            assert caps['statistics'] is True and caps['diagnostics'] is True
        page = get('/').content.replace(b'\r\n', b'\n')
        assert page == render_web(ROOT).encode()
        system = api('system')
        assert system['version'] == version and system['ota_ready']
        assert system['valid'] and system['source'] == 'uart' and not system['failures']
        assert (system['model_raw'], system['protocol_raw']) == (60062, 8)
        assert (system['uart_baud'], system['unit']) == (115200, 1)
        if version.startswith('0.8.'):
            assert system['installation_saved'] and len(system['boot_id']) == 16
            assert system['ip'] == str(ip) and system['hostname']
            assert api('ota')['ready'] is True
        sample = api('measurement')
        m = sample['measurement']
        assert sample['valid'] and m['output'] is False
        assert m['voltage_v'] == m['current_a'] == m['power_w'] == 0
        protection = api('protection')
        assert protection['valid'] and protection['protection'] == 0 and protection['limits']
        deadline = time.monotonic() + 80
        stats = api('statistics')
        while stats['samples'] < 60 and time.monotonic() < deadline:
            time.sleep(2)
            stats = api('statistics')
        system = api('system')
        assert system['valid'] and not system['failures'] and system['ota_ready']
        assert stats['samples'] >= 60 and stats['covered_ms'] > 0 and not stats['gaps']
        assert stats['charge_ah'] == stats['energy_wh'] == stats['output_ms'] == 0
        history = api('history')['samples']
        assert len(history) == 60
        assert all(u['age_ms'] > v['age_ms'] for u, v in zip(history, history[1:]))
        backend = Backend(base) if public else Backend(base, auth['password'], username=auth['user'])
        for name in ('status', 'measure', 'protection', 'history', 'statistics', 'diagnostics'):
            result = call(backend, 'riden_' + name, {'limit': 60} if name == 'history' else {})
            assert result['source'] == 'uart' and result['simulated'] is False
            if name == 'history':
                assert len(result['samples']) == 60
            elif name == 'statistics':
                assert result['samples'] >= stats['samples'] and not result['gaps']
                assert result['charge_ah'] == result['energy_wh'] == result['output_ms'] == 0
            else:
                assert result['valid']
                if name == 'diagnostics':
                    assert result['success_pct'] == 100 and not result['failures']
        print('PASS', system, protection['limits'], stats)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', type=ipaddress.IPv4Address)
    parser.add_argument('version')
    args = parser.parse_args()
    if not args.ip.is_private or args.ip.is_loopback or args.ip.is_unspecified:
        parser.error('Expected private LAN address')
    check(args.ip, args.version)
