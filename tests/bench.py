"""Read-only acceptance test against an isolated RidenLink board."""
from pathlib import Path
import ipaddress
import json
import sys
import argparse
import requests

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from web_bundle import render_web
sys.path.insert(0,str(ROOT/'mcp'))
from riden_tools import Backend,call


def check(ip,source,version):
    base='http://'+str(ip)
    backend=Backend(base)
    with requests.Session() as session:
        session.trust_env=False
        for path in ['/','/api/v1/status','/api/v1/history']:
            res=session.get(base+path,timeout=4,allow_redirects=False)
            assert res.status_code==200
            if path=='/':
                assert res.content.replace(b'\r\n',b'\n')==render_web(ROOT).encode()
        results={n:call(backend,'riden_'+n,{}) for n in ('status','measure','protection','history')}
        assert all(r['source']==source for r in results.values())
        state=results['status']
        assert state['version']==version and state['ota_ready']
        samples=results['history']['samples']
        if source=='simulator':
            assert all(r['simulated'] is True for r in results.values())
            assert results['measure']['measurement']['voltage_v']==12.34
            assert results['protection']['protection']==0 and samples
        else:
            assert not state['valid'] and not samples
            assert results['measure']['measurement'] is None and results['protection']['protection'] is None
        print('PASS',state,'samples',len(samples))


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('ip',type=ipaddress.IPv4Address)
    parser.add_argument('source',choices=['disabled','simulator'])
    parser.add_argument('version')
    args=parser.parse_args()
    if not args.ip.is_private or args.ip.is_loopback or args.ip.is_unspecified:
        raise SystemExit('Expected LAN address')
    check(args.ip,args.source,args.version)
