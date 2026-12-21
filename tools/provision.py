"""Configure only the physically attached bench firmware, never the RD6006."""
import argparse
import json
import re
import time
from serial import Serial
from serial.tools import list_ports
from build import LOCAL


def frame(wifi):
    fields = [wifi[k].encode('utf-8') for k in ('ssid','password')]
    if (not 1 <= len(fields[0]) <= 32 or not 8 <= len(fields[1]) <= 63
        or any(b in b'\t\r\n\0' for field in fields for b in field)):
        raise ValueError('Invalid Wi-Fi settings')
    return b'RL1\t'+b'\t'.join(fields)+b'\n'


def query(port):
    port.write(b'\nRL?\n')
    until = time.monotonic()+2
    while time.monotonic()<until:
        match=re.fullmatch(rb'RL1 ([\w.-]+) ([0-9a-f]{6}) ([0-9.]+|\(IP unset\))',port.readline().strip())
        if match:
            version,chip,ip=(s.decode('ascii') for s in match.groups())
            return version,chip,'0.0.0.0' if ip=='(IP unset)' else ip
    raise SystemExit('Bench handshake failed. No automatic retry.')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('port')
    parser.add_argument('--configure',metavar='EXPECTED_CHIP_ID')
    args=parser.parse_args()
    if not any(p.device==args.port and (p.vid,p.pid)==(0x403,0x6015) for p in list_ports.comports()):
        raise SystemExit('Expected FT231X')
    with Serial(args.port,115200,timeout=.25,write_timeout=2) as port:
        version,chip,ip=query(port)
        print('Bench:',version,chip,ip)
        if args.configure:
            if chip!=args.configure:
                raise SystemExit('Wrong chip')
            try:
                payload=frame(json.loads((LOCAL/'wifi.json').read_text('utf-8-sig')))
            except (KeyError,ValueError,TypeError,AttributeError,OSError):
                raise SystemExit('Check local/wifi.json')
            port.write(payload)
            # A candidate must obtain and hold a DHCP lease before it is saved.
            deadline = time.monotonic() + 40
            while time.monotonic() < deadline:
                response = port.readline().strip()
                if response == b'RL1 SAVE FAILED':
                    raise SystemExit('Wi-Fi test or save failed')
                if response == b'RL1 SAVED':
                    break
            else:
                raise SystemExit('Save not confirmed')
            for _ in range(20):
                time.sleep(1)
                # The device may be booting after committing its configuration.
                try:
                    _,_,ip=query(port)
                except SystemExit:
                    continue
                if ip!='0.0.0.0':
                    print('IP:',ip)
                    break
            else:
                raise SystemExit('No DHCP address yet')
