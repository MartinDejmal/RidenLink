"""Check one OFF to ON transition with a known CV load. Only public GETs."""
import argparse
import ipaddress
import json
from pathlib import Path
import time

import requests

LOCAL = Path(__file__).resolve().parents[1] / 'local'
SERIES = LOCAL / 'load040-series.json'


def capture(ip):
    with requests.Session() as session:
        session.trust_env = False

        def api(key):
            r = session.get(f'http://{ip}/api/v1/{key}', timeout=5, allow_redirects=False)
            assert r.status_code == 200
            return r.json()

        for _ in range(6):
            s = api('system')
            t = api('statistics')
            h = api('history')['samples']
            if s['sequence'] == t['samples'] == api('status')['sequence']:
                return [s, t, h]
    raise RuntimeError('No matching sequence across endpoints')


def verify(data):
    # The first window must still include the idle period. Earlier samples
    # were zero, so integrate only retained data but use full session time.
    assert data[0][2][0]['voltage_v'] == 0
    rows=[]
    previous=0
    for s,t,h in data:
        n=t['samples']
        assert s['sequence']==n and s['valid'] and s['source']=='uart'
        assert s['measurement']['output'] and s['measurement']['protection']==0 and s['measurement']['mode']=='CV'
        assert s['failures']==t['gaps']==0 and t['output_changes']==1
        if previous:
            assert 0<n-previous<60
            overlap = 60 - (n - previous)
            for old,new in zip(rows[-overlap:],h[:overlap]):
                assert all(old[k]==new[k] for k in ('voltage_v','current_a','power_w'))
        for r in h[-(n-previous):]:
            rows.append(dict(r,ms=t['covered_ms']-r['age_ms']+h[-1]['age_ms']))
        previous=n
        assert all(0<b['ms']-a['ms']<3000 for a,b in zip(rows,rows[1:]))
        for k,c in [('voltage_v',None),('current_a','charge_ah'),('power_w','energy_wh')]:
            vals=[r[k] for r in rows]
            integral=sum((a[k]+b[k])*(b['ms']-a['ms'])/2 for a,b in zip(rows,rows[1:]))
            assert (min(vals),max(vals))==(t[k]['min'],t[k]['max'])
            assert abs(integral/t['covered_ms']-t[k]['avg'])<0.0000051,(k,integral/t['covered_ms'],t[k])
            if c: assert abs(integral/3600000-t[c])<0.0000000051
    on_ms = rows[-1]['ms'] - next(r['ms'] for r in rows if r['voltage_v'])
    assert on_ms == t['output_ms']
    print(len(rows), t, s['measurement'])
    print('max W diff', max(abs(r['voltage_v']*r['current_a']-r['power_w']) for r in rows))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--capture', type=ipaddress.IPv4Address)
    args = parser.parse_args()
    if args.capture:
        ip = args.capture
        if not ip.is_private or ip.is_loopback or ip.is_unspecified:
            parser.error('Expected private LAN address')
        data = []
        for i in range(10):
            if i:
                time.sleep(10)
            data.append(capture(ip))
            verify(data)
        SERIES.write_text(json.dumps(data))
    else:
        verify(json.loads(SERIES.read_text()))
