"""Verify overlapping snapshots when a load starts drawing from an enabled output."""
import argparse
import ipaddress
import json
from pathlib import Path
import time

from loaded_session import capture


def verify(data):
    start, baseline, first = data[0]
    assert first[0]['current_a'] == first[0]['power_w'] == 0
    assert baseline['gaps'] == 0 and baseline['output_changes'] == 1
    rows = []
    fields = ('voltage_v', 'current_a', 'power_w')
    for system, stats, history in data:
        assert system['valid'] and system['source'] == stats['source'] == 'uart'
        assert system['sequence'] == stats['samples'] and len(history) == 60
        assert system['version'] == start['version'] and system['uptime_s'] >= start['uptime_s']
        for key in ('failures', 'timeouts', 'crc_errors', 'wifi_reconnects'):
            assert system[key] == start[key], key
        m = system['measurement']
        assert m['output'] and m['mode'] == 'CV' and not m['protection']
        assert m['current_a'] > 0 and m['power_w'] > 0
        assert all(m[key] == history[-1][key] for key in fields)
        assert stats['gaps'] == 0 and stats['output_changes'] == 1
        assert stats['output_ms'] - baseline['output_ms'] == stats['covered_ms'] - baseline['covered_ms']
        window = [(stats['covered_ms'] + history[-1]['age_ms'] - r['age_ms'],
                   *(r[k] for k in fields)) for r in history]
        if rows:
            count = stats['samples'] - previous
            assert 0 < count < 60 and rows[-(60-count):] == window[:-count]
            rows.extend(window[-count:])
        else:
            rows.extend(window)
        previous = stats['samples']
        assert all(0 < b[0]-a[0] <= 3000 for a,b in zip(rows, rows[1:]))
        for i,key in enumerate(fields, 1):
            # Compare session averages using the first reported average (5 decimals)
            # as a baseline for samples no longer in the ring at capture start.
            area = sum((b[0]-a[0])*(a[i]+b[i])/2 for a,b in zip(rows[59:], rows[60:]))
            expected = (baseline[key]['avg'] * baseline['covered_ms'] + area) / stats['covered_ms']
            assert abs(expected - stats[key]['avg']) <= 0.0000101
            assert stats[key]['max'] == max(baseline[key]['max'], max(r[i] for r in rows))
            assert stats[key]['min'] == min(baseline[key]['min'], min(r[i] for r in rows))
        # A non-zero earlier load would make these absolute checks fail.
        for i,key in ((2, 'charge_ah'), (3, 'energy_wh')):
            total = sum((b[0]-a[0])*(a[i]+b[i])/2 for a,b in zip(rows, rows[1:]))
            assert abs(total / 3600000 - stats[key]) <= 0.0000000051, key
    active = [r for r in rows if r[2] > 0]
    print('PASS', len(rows), 'samples,', len(active), 'with current, elapsed ms', rows[-1][0]-rows[0][0])
    print('Ranges V/A/W', [(min(r[i] for r in active), max(r[i] for r in active)) for i in (1,2,3)])
    print('Max |U*I-P| W', max(abs(v*c-p) for _,v,c,p in rows))
    print('Final stats', stats)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('file', type=Path)
    parser.add_argument('--capture', type=ipaddress.IPv4Address)
    args = parser.parse_args()
    if args.capture:
        if not any(args.capture in ipaddress.ip_network(cidr) for cidr in
                   ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')):
            parser.error('Expected private LAN address')
        with args.file.open('x', encoding='utf8') as out:
            for i in range(13):
                if i:
                    time.sleep(10)
                print(json.dumps(capture(args.capture)), file=out, flush=True)
    verify([json.loads(line) for line in args.file.read_text(encoding='utf8').splitlines()])
