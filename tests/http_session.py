"""Read-only HTTP comparison. No credentials, redirects or transparent retries."""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from http.client import HTTPConnection, HTTPException
import ipaddress
import json
import statistics
import sys
import time
from threading import Event


def read(client, path, mode):
    reused = client.sock is not None
    t = time.monotonic()
    stage = 'connect'
    try:
        if not reused:
            client.connect()
        stage = 'send'
        client.request('GET', '/api/v1/' + path, headers={'Connection': mode})
        stage = 'headers'
        response = client.getresponse()
        stage = 'body'
        data = response.read(131073)
        stage = 'validate'
        if response.status != 200:
            raise ValueError('status')
        result = json.loads(data)
        if result['source'] != 'uart' or not result.get('valid', True):
            raise ValueError('invalid')
        return 'ok', result, reused, time.monotonic() - t
    except (HTTPException, OSError, KeyError, ValueError) as error:
        client.close()
        return stage + '/' + type(error).__name__, {}, reused, time.monotonic() - t
    finally:
        if mode == 'close':
            client.close()


def series(ip, mode, paths, cycles, offset, stop):
    client = HTTPConnection(ip, 80, timeout=4)
    counts, latencies, reuse = Counter(), [], 0
    consecutive = 0
    start = time.monotonic() + offset
    try:
        for i in range(cycles):
            if stop.wait(max(0, start + 2*i - time.monotonic())):
                break
            path = paths[i % len(paths)]
            status, _, reused, elapsed = read(client, path, mode)
            counts[status] += 1
            reuse += int(reused)
            latencies.append(round(elapsed * 1000))
            consecutive = 0 if status == 'ok' else consecutive + 1
            if consecutive >= 2:
                stop.set()
            if status != 'ok':
                print(mode, i, path, status, reused, latencies[-1], flush=True)
    finally:
        client.close()
    if not latencies:
        return False
    print(mode, paths, dict(counts), 'reuse attempts', reuse, 'ms median/p95/max',
          statistics.median(latencies), sorted(latencies)[int(.95*len(latencies))], max(latencies), flush=True)
    return counts['ok'] == cycles and reuse == 0


def run(ip, cycles):
    client = HTTPConnection(ip, 80, timeout=4)
    first = read(client, 'system', 'close')[1]
    if first.get('model_raw') != 60062 or not first.get('valid'):
        raise RuntimeError('Expected fresh UART data from RD6006')
    paths = ['status', 'measurement', 'system', 'statistics', 'history']
    stop = Event()
    with ThreadPoolExecutor(max_workers=3) as pool:
        tasks = [pool.submit(series, ip, 'keep-alive', paths, cycles, 0, stop),
                 pool.submit(series, ip, 'close', paths, cycles, .35, stop),
                 pool.submit(series, ip, 'close', ['status'], cycles, 1, stop)]
        ok = all([task.result() for task in tasks])
    last = read(client, 'system', 'close')[1]
    if last.get('model_raw') != 60062 or not last.get('valid'):
        return False
    for key in ('uptime_s', 'sequence', 'failures', 'wifi_reconnects', 'heap_free'):
        print(key, first[key], last[key])
    if 'http_restarts' in first:
        print('http_restarts', first['http_restarts'], last.get('http_restarts'))
        ok = ok and first['http_restarts'] == last.get('http_restarts')
    return ok and last['sequence'] > first['sequence'] and last['uptime_s'] > first['uptime_s'] and all(
        first[k] == last[k] for k in ('version', 'failures', 'wifi_reconnects'))


if __name__ == '__main__':
    target = ipaddress.IPv4Address(sys.argv[1])
    rounds = int(sys.argv[2]) if len(sys.argv) > 2 else 150
    if not any(target in ipaddress.ip_network(cidr) for cidr in ('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16')) or not 5 <= rounds <= 1800:
        raise SystemExit('Specify private LAN IPv4 and 5–1800 rounds')
    sys.exit(0 if run(str(target), rounds) else 1)
