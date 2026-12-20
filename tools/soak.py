"""Time-limited local GET-only monitor for an installed, idle RidenLink."""
import argparse
import datetime as dt
import ipaddress
import json
from pathlib import Path
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'mcp'))
from riden_tools import Backend, ToolError


def run(ip, hours, interval):
    local = ROOT / 'local'
    api = Backend('http://' + str(ip))
    directory = local / time.strftime('soak-%Y%m%d-%H%M%S')
    directory.mkdir(parents=True)
    start = time.time()
    deadline = start + hours * 3600
    report = dict(polls=0, errors=0, invalid=0, restarts=0, failures_added=0,
                  reconnects_added=0, min_heap=None, max_latency_ms=0, state='running',
                  end_utc=dt.datetime.fromtimestamp(deadline, dt.timezone.utc).isoformat())
    previous = None
    consecutive_errors = 0
    with (directory / 'samples.jsonl').open('x', encoding='utf8') as log:
        while True:
            if (directory / 'STOP').exists() or time.time() >= deadline:
                report['state'] = 'stopped' if (directory / 'STOP').exists() else 'finished'
            else:
                report['polls'] += 1
                row = dict(time_utc=dt.datetime.now(dt.timezone.utc).isoformat())
                before = time.monotonic()
                try:
                    data = api.get('/api/v1/system')
                    if data.get('source') != 'uart' or data.get('model_raw') != 60062:
                        report['state'] = 'unexpected device'
                    else:
                        for k in ('version', 'sequence', 'uptime_s', 'heap_free', 'heap_min',
                                  'heap_fragmentation_pct', 'rssi_dbm', 'wifi_reconnects',
                                  'failures', 'age_ms', 'valid', 'crc_errors', 'timeouts'):
                            row[k] = data[k]
                        row['output'] = (data.get('measurement') or {}).get('output')
                        if row['output'] is True:
                            report['state'] = 'output active'
                        if not row['valid'] or row['age_ms'] is None or row['age_ms'] >= 3000:
                            report['invalid'] += 1
                        if previous:
                            reset = row['uptime_s'] < previous['uptime_s'] or row['sequence'] < previous['sequence']
                            report['restarts'] += int(reset)
                            for field, counter in [('failures','failures_added'), ('wifi_reconnects','reconnects_added')]:
                                report[counter] += max(0, row[field] - (0 if reset else previous[field]))
                        previous = row.copy()
                        report['min_heap'] = min(report['min_heap'] or row['heap_free'], row['heap_free'])
                        report['latest'] = row
                        consecutive_errors = 0
                except (ToolError, ValueError, TypeError, KeyError) as error:
                    row['error'] = type(error).__name__
                    report['errors'] += 1
                    consecutive_errors += 1
                    if consecutive_errors >= 5:
                        report['state'] = 'unavailable'
                row['latency_ms'] = round((time.monotonic() - before)*1000)
                report['max_latency_ms'] = max(report['max_latency_ms'], row['latency_ms'])
                print(json.dumps(row), file=log, flush=True)
            tmp = directory / 'summary.tmp'
            tmp.write_text(json.dumps(report, indent=2), encoding='utf8')
            tmp.replace(directory / 'summary.json')
            if report['state'] != 'running':
                break
            time.sleep(max(0, min(interval, deadline - time.time())))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ip', type=ipaddress.IPv4Address)
    parser.add_argument('--hours', type=float, default=7)
    parser.add_argument('--interval', type=int, default=30)
    args = parser.parse_args()
    if not any(args.ip in ipaddress.ip_network(cidr) for cidr in ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')):
        parser.error('Expected private IPv4 address')
    if not 0 < args.hours <= 24 or not 5 <= args.interval <= 300:
        parser.error('Choose up to 24 h and interval 5..300 seconds')
    run(args.ip, args.hours, args.interval)
