"""Send a locally built release to one known board. Do not retry writes automatically."""
import argparse
import importlib.util
import ipaddress
import json
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import time
import requests
from serial.tools import list_ports
from build import LOCAL, ser, padding, hashes


def verify(blob, public):
    size, = struct.unpack('<I', blob[-4:])
    if size != public.key_size//8 or len(blob) <= size+4:
        raise ValueError('Signature length')
    body = blob[:-size-4]
    public.verify(blob[-size-4:-4], body, padding.PKCS1v15(), hashes.SHA256())
    return body


def status(ip, auth):
    with requests.Session() as session:
        session.trust_env = False
        url = f'http://{ip}/api/v1/status'
        r = session.get(url, allow_redirects=False, timeout=4)
        if r.status_code == 401:  # Legacy firmware through rc1.
            r = session.get(url, auth=(auth['user'], auth['password']),
                            allow_redirects=False, timeout=4)
        if r.status_code != 200:
            raise RuntimeError(f'Status HTTP {r.status_code}')
        return r.json()


def check_target(current, version, output_off, isolated_bench=False):
    if current.get('version') == version or current.get('ota_ready') is not True:
        raise SystemExit('Not a new build, or OTA unavailable. Check the device.')
    if current.get('source') not in ('uart', 'simulator', 'disabled'):
        raise SystemExit('Unknown data source. Inspect the target.')
    if current['source'] != 'uart' and not isolated_bench:
        raise SystemExit('Confirm physical isolation from the RD6006 with --isolated-bench.')
    if current['source'] == 'uart':
        sample = current.get('measurement') or {}
        age = current.get('age_ms')
        if (not output_off or current.get('valid') is not True or type(age) is not int
                or not 0 <= age < 3000 or current.get('model_raw') != 60062
                or not isinstance(sample, dict) or sample.get('output') is not False
                or any(type(sample.get(k)) not in (int, float) or sample[k] != 0
                       for k in ('voltage_v', 'current_a', 'power_w'))):
            raise SystemExit('Installed RD60062 requires panel confirmation and fresh OFF / zero readings.')


def ota(ip, auth, image, version, output_off=False, isolated_bench=False):
    current = status(ip,auth)
    check_target(current, version, output_off, isolated_bench)
    print('Before:',current['version'],flush=True)
    if image.stat().st_size >= current['ota_space'] or Path(str(image)+'.signed').exists():
        raise SystemExit('Unexpected image or insufficient space.')
    path = Path.home()/'.platformio/packages/framework-arduinoespressif8266/tools/espota.py'
    spec = importlib.util.spec_from_file_location('espota',path)
    sender = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sender)
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as route:
        route.connect((ip,8266))
        local = route.getsockname()[0]
    result = sender.serve(ip,local,8266,8267,auth['ota'],str(image))
    print('Sender returned',result,'checking boot...',flush=True)
    for _ in range(25):
        time.sleep(2)
        try:
            now = status(ip,auth)
            if now['version']==version and now['ota_ready']:
                print('Confirmed',now)
                return
        except (requests.RequestException,RuntimeError,ValueError):
            pass
    raise SystemExit('Boot not confirmed. Inspect status and IP before any further attempt.')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('version')
    proof = parser.add_mutually_exclusive_group()
    proof.add_argument('--output-off',action='store_true',help='Output confirmed OFF and zero readings')
    proof.add_argument('--isolated-bench',action='store_true',help='Non-UART target physically separate from RD6006')
    dest = parser.add_mutually_exclusive_group(required=True)
    dest.add_argument('--ip',type=ipaddress.IPv4Address)
    dest.add_argument('--serial',metavar='PORT')
    args=parser.parse_args()
    if not re.fullmatch(r'[0-9A-Za-z][0-9A-Za-z._-]{0,39}',args.version):
        raise SystemExit('Invalid version')
    directory=LOCAL/args.version
    image=directory/'ota.bin'
    key=ser.load_pem_private_key((LOCAL/'signing.pem').read_bytes(),password=None)
    data=verify(image.read_bytes(),key.public_key())
    if data != (directory/'serial.bin').read_bytes():
        raise SystemExit('Serial and OTA images differ')
    if args.ip:
        if not args.ip.is_private or args.ip.is_loopback or args.ip.is_unspecified:
            raise SystemExit('Use the private LAN address of the device')
        ota(str(args.ip),json.loads((LOCAL/'access.json').read_text()),image,args.version,
            args.output_off,args.isolated_bench)
    else:
        port=next((x for x in list_ports.comports() if x.device==args.serial),None)
        if not port or (port.vid,port.pid)!=(0x403,0x6015):
            raise SystemExit('Expected FT231X on bench')
        esptool = Path.home()/'.platformio/packages/tool-esptoolpy/esptool.py'
        if not esptool.is_file():
            raise SystemExit('Missing PlatformIO tool-esptoolpy. Build ESP8266 firmware first.')
        base=[sys.executable,str(esptool),'--chip','esp8266','--port',port.device,
              '--baud','115200','--before','no_reset','--after']
        probe=subprocess.check_output(base+['no_reset','--no-stub','flash_id'],text=True,timeout=20)
        if 'Detected flash size: 4MB' not in probe or 'Device: 4016' not in probe:
            raise SystemExit('Unexpected flash')
        print('FT231X, ESP8266, 4 MB confirmed',flush=True)
        subprocess.run(base+['soft_reset','write_flash','--flash_size','keep','0x0',
                       str(directory/'serial.bin')],check=True,timeout=120)


if __name__=='__main__':
    main()
