"""Bench only. Respond to known FC03 requests from RidenLink in --serial-fixture mode."""
from pathlib import Path
import argparse
import ipaddress
import json
import struct
import sys
import time
from serial import Serial
from serial.tools import list_ports
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from deploy import status,LOCAL

WORDS = {0:[60062,0,1,142],512:[0x1234,8],515:[0x7001,1250,1500,4800,1234,1234,0,1523],
         525:[0x100],527:[32,24],538:[1400,2000,0,2200,0,0,0,0]}


def packet(body):
    crc=0xffff
    for b in body:
        crc^=b
        for _ in range(8):
            crc=(crc>>1)^(0xa001 if crc&1 else 0)
    return body+struct.pack('<H',crc)


def cycle(port, corrupt=False):
    end=time.monotonic()+6
    expected=list(WORDS)
    seen=[]
    while time.monotonic()<end:
        frame=port.read(8)
        if not frame:
            continue
        if len(frame)!=8 or frame[:2]!=b'\x01\x03' or frame!=packet(frame[:6]):
            raise RuntimeError('Unexpected frame '+frame.hex())
        start,count=struct.unpack('>HH',frame[2:6])
        if start!=expected[len(seen)] or count!=len(WORDS[start]):
            raise RuntimeError('Unexpected range')
        seen.append(start)
        response=packet(bytes([1,3,2*count])+struct.pack('>'+str(count)+'H',*WORDS[start]))
        if corrupt:
            port.write(response[:-1]+bytes([response[-1]^1]))
            break
        port.write(response)
        if seen==expected:
            break
    if not seen or (not corrupt and seen!=expected):
        raise RuntimeError('Incomplete cycle')
    time.sleep(.08)
    print('Bad CRC' if corrupt else 'Valid',seen)


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('port')
    p.add_argument('ip',type=ipaddress.IPv4Address)
    args=p.parse_args()
    if not args.ip.is_private or args.ip.is_loopback or args.ip.is_unspecified:
        raise SystemExit('Expected private LAN address')
    auth=json.loads((LOCAL/'access.json').read_text())
    def read():
        result=status(str(args.ip),auth)
        assert result['source']=='simulator' and result['version'].endswith('-fixture')
        return result
    assert any(port.device==args.port and (port.vid,port.pid)==(0x403,0x6015)
               for port in list_ports.comports())
    read()
    with Serial(args.port,115200,timeout=.5,write_timeout=1) as uart:
        uart.reset_input_buffer()
        cycle(uart)
        result=read()
        print(result)
        assert result['valid'] and result['measurement']['voltage_v']==12.34
        cycle(uart,True)
        result=read()
        assert not result['valid'] and result['poll_error']==5
        cycle(uart)
        assert read()['valid']
        time.sleep(3.2)
        assert not read()['valid']
        print('PASS: physical UART, CRC rejection, recovery, loss of data')
