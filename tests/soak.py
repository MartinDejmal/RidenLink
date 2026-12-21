"""Concurrent Chrome admin, Electron CSV and loopback HTTP MCP. No output commands."""
import argparse
import ipaddress
import json
from pathlib import Path
import secrets
import subprocess
import sys
import threading
import time

import requests

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'mcp'))
from riden_mcp import Backend, Server


class ObservedBackend(Backend):
    attempts = 0

    def __init__(self, host):
        super().__init__(host)
        self.transport_errors = []

    def _transport_error(self, stage, exc):
        self.transport_errors.append(dict(stage=stage, error=type(exc).__name__,
                                          code=getattr(exc, 'errno', None)))

    def _get_once(self, path, timeout):
        self.attempts += 1
        return super()._get_once(path, timeout)


def run(host, seconds, idle=False, candidate=False, memories=False, anonymous=False, late_logins=0):
    target = ROOT / 'local' / time.strftime('soak-%Y%m%d-%H%M%S')
    target.mkdir()
    print(target.name, flush=True)
    key = secrets.token_hex(24)
    backend = ObservedBackend('http://' + host)
    with Server(('127.0.0.1', 0), key, backend) as server, requests.Session() as client:
        client.trust_env = False
        client.headers.update({'Authorization': 'Bearer ' + key, 'MCP-Protocol-Version': '2025-11-25'})
        threading.Thread(target=server.serve_forever, daemon=True).start()

        def rpc(n, name, slot=None):
            arguments = {'limit': 60} if name == 'history' else {}
            if name == 'get_memory':
                arguments = {'id': slot}
            response = client.post(f'http://127.0.0.1:{server.server_port}/mcp', timeout=9,
                                   allow_redirects=False, json={'jsonrpc': '2.0', 'id': n,
                                   'method': 'tools/call', 'params': {'name': 'riden_' + name,
                                   'arguments': arguments}})
            response.raise_for_status()
            message = response.json()
            if 'error' in message:
                raise RuntimeError('RPC error')
            if message['result'].get('isError'):
                raise ConnectionError('MCP tool error')
            return message['result']['structuredContent']

        initial = rpc(0, 'diagnostics')
        assert initial['model_raw'] == 60062 and initial['valid'] and initial['source'] == 'uart'
        print(initial, flush=True)
        args = {'web': ['node', 'tests/web/live.cjs', host, str(seconds)],
                'desktop': ['node', 'desktop/node_modules/electron/cli.js', 'desktop/smoke.cjs',
                            '--live-ip=' + host, '--expect-load', '--soak-seconds=' + str(seconds)]}
        if candidate:
            args['web'].append('--candidate')
        if idle:
            args['desktop'].remove('--expect-load')
        if memories:
            args['web'].append('--memories')
        if anonymous:
            args['web'].append('--anonymous')
        jobs = {}
        for name, cmd in args.items():
            with (target / (name + '.log')).open('wb') as log:
                jobs[name] = subprocess.Popen(cmd, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
        start = time.monotonic()
        failures = count = joined = 0
        last = initial
        names = ['diagnostics', 'measure', 'statistics', 'status', 'protection', 'history']
        slots_seen = set()
        bank = None
        slot = 0
        if memories:
            names.extend(['list_memories', 'get_memory'])
        with (target / 'mcp.jsonl').open('w', encoding='utf8') as log:
            while time.monotonic() - start < seconds + 10:
                name = names[count % len(names)]
                count += 1
                now = time.monotonic()
                # Each join uses a fresh browser profile, then signs out again.
                if joined < late_logins and now - start >= 20 + joined * 40:
                    joined += 1
                    label = f'join-{joined}'
                    with (target / (label + '.log')).open('wb') as guest:
                        jobs[label] = subprocess.Popen(
                            ['node', 'tests/web/live.cjs', host, '15'], cwd=ROOT,
                            stdout=guest, stderr=subprocess.STDOUT)
                backend.transport_errors = []
                before = backend.attempts
                row = {'s': round(now - start, 2), 'tool': name}
                try:
                    data = rpc(count, name, slot)
                    if name == 'list_memories':
                        bank = data['memories']
                        assert [item['id'] for item in bank] == list(range(10))
                    if name == 'get_memory':
                        row['slot'] = slot
                        assert bank and data['memory'] == bank[slot]
                        slots_seen.add(slot)
                        slot = (slot + 1) % 10
                    assert data['source'] == 'uart' and data.get('valid', True)
                    if idle and name == 'measure':
                        m = data['measurement']
                        assert m['output'] is False
                        assert m['voltage_v'] == m['current_a'] == m['power_w'] == 0
                    if name == 'diagnostics':
                        row.update(data)
                        assert data['version'] == initial['version'] and data['uptime_s'] >= last['uptime_s']
                        assert data['sequence'] >= last['sequence'] and data['failures'] == initial['failures']
                        assert data['wifi_reconnects'] == initial['wifi_reconnects']
                        assert data.get('http_restarts') == initial.get('http_restarts')
                        last = data
                    if name == 'statistics':
                        row.update(data)
                        assert data['gaps'] == 0
                except Exception as exc:
                    row['error'] = type(exc).__name__
                    failures += 1
                if backend.transport_errors:
                    row['transport_errors'] = backend.transport_errors
                row['attempts'] = backend.attempts - before
                row['ms'] = round((time.monotonic()-now)*1000)
                print(json.dumps(row), file=log, flush=True)
                if count % 30 == 1:
                    print(count, failures, last['sequence'], last['heap_free'], {k:p.poll() for k,p in jobs.items()}, flush=True)
                time.sleep(max(0, now + 2 - time.monotonic()))
        server.shutdown()
        result = {k:p.wait(timeout=120) for k,p in jobs.items()}
        if memories:
            result.update(memory_slots=sorted(slots_seen))
            if len(slots_seen) != 10:
                print('Incomplete MCP memory coverage', sorted(slots_seen))
        result.update(late_logins=joined, mcp_calls=count, mcp_errors=failures, elapsed_s=round(time.monotonic()-start))
        (target / 'result.json').write_text(json.dumps(result))
        print(result, flush=True)
        return int(bool(failures or joined != late_logins or any(result[k] for k in jobs)
                        or (memories and len(slots_seen) != 10)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('ip', type=ipaddress.IPv4Address)
    parser.add_argument('seconds', type=int)
    parser.add_argument('--idle', action='store_true', help='Require OFF and zero readings throughout')
    parser.add_argument('--candidate', action='store_true', help='Load local web HTML in test Chrome only')
    parser.add_argument('--memories', action='store_true',
                        help='Read all slots via Chrome and cycle through MCP memory details')
    parser.add_argument('--anonymous', action='store_true', help='Do not log Chrome into an admin session')
    parser.add_argument('--late-logins', type=int, default=0,
                        help='Additional Chrome admin joins at 20s, 60s, etc. Each signs out after observation')
    args = parser.parse_args()
    if args.late_logins < 0 or (args.late_logins and
                               (args.seconds < args.late_logins * 40 + 10 or args.candidate)):
        parser.error('Late logins require installed HTML and 40 seconds per join plus 10 seconds')
    if not str(args.ip).startswith(('192.168.', '10.')) or not 30 <= args.seconds <= 10800:
        parser.error('Expected private LAN address and 30–10800 seconds')
    if args.memories and args.seconds < 160:
        parser.error('Allow at least 160 seconds for all ten MCP memory slots')
    sys.exit(run(str(args.ip), args.seconds, args.idle, args.candidate, args.memories, args.anonymous, args.late_logins))
