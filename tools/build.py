"""Local build and signing. Run with the PlatformIO Python interpreter."""
import argparse
import gzip
import os
import json
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess
import sys
from cryptography.hazmat.primitives import hashes, serialization as ser
from cryptography.hazmat.primitives.asymmetric import padding, rsa

ROOT = Path(__file__).resolve().parents[1]
LOCAL = ROOT / 'local'
FW = ROOT / 'firmware'


def put(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def credentials():
    LOCAL.mkdir(exist_ok=True)
    keyfile, access = LOCAL/'signing.pem', LOCAL/'access.json'
    if keyfile.exists() != access.exists():
        raise SystemExit('Incomplete credentials. Restore local backup before building.')
    if not keyfile.exists():
        key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        with keyfile.open('xb') as f:
            f.write(key.private_bytes(ser.Encoding.PEM, ser.PrivateFormat.PKCS8, ser.NoEncryption()))
        with access.open('x') as f:
            json.dump(dict(user='riden', password=secrets.token_urlsafe(18),
                           ota=secrets.token_hex(24)), f, indent=2)
    return (ser.load_pem_private_key(keyfile.read_bytes(), password=None),
            json.loads(access.read_text('utf-8-sig')))


def sign(data, key):
    sig = key.sign(data, padding.PKCS1v15(), hashes.SHA256())
    key.public_key().verify(sig, data, padding.PKCS1v15(), hashes.SHA256())
    return data + sig + struct.pack('<I', len(sig))


def trailer(args):
    control = args.control
    target = (int(args.simulator), int(args.bench), args.baud or 0, args.address or 1,
              int(args.serial_fixture), int(control in ('set', 'full')), int(control in ('off', 'full')))
    magic = 'RIDENLINK-OTA1' if args.distributable else 'RIDENLINK-PRV1'
    text = magic + '\0' + ','.join(map(str, target)) + '\0' + args.version + '\0'
    if len(text) > 96:
        raise ValueError('OTA metadata too large')
    return text.encode('ascii').ljust(96, b'\0')


def prepare(args):
    if not re.fullmatch(r'[0-9A-Za-z][0-9A-Za-z._-]{0,39}', args.version):
        raise SystemExit('Invalid version')
    release_key = getattr(args, 'release_public_key', None)
    if release_key:
        # A release uses the already established publisher key. Never generate
        # or replace a missing or different one.
        key_path = Path(os.environ.get('RIDEN_RELEASE_KEY_FILE', LOCAL / 'signing.pem'))
        key = ser.load_pem_private_key(key_path.read_bytes(), password=None)
        trusted = ser.load_pem_public_key(release_key.read_bytes())
        if (not isinstance(key, rsa.RSAPrivateKey) or key.key_size != 2048 or
                key.public_key().public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo) !=
                trusted.public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)):
            raise SystemExit('Publisher key does not match the trusted desktop release key.')
    else:
        key, auth = credentials()
    pem = key.public_key().public_bytes(ser.Encoding.PEM, ser.PublicFormat.SubjectPublicKeyInfo).decode()
    # One static initial password per installation, independent of OTA credentials.
    initial = LOCAL / 'admin-password.txt'
    if not release_key and not initial.exists():
        with initial.open('x', encoding='ascii') as file:
            file.write(secrets.token_urlsafe(18))
    password = initial.read_text(encoding='ascii').strip() if not release_key else None
    if not release_key and not re.fullmatch(r'[!-~]{12,48}', password):
        raise SystemExit('Invalid initial admin password')
    values = dict(PUBLIC_KEY_PEM=pem)
    header = '#pragma once\n'+''.join('#define RIDEN_%s %s\n' % (k,json.dumps(v,ensure_ascii=False)) for k,v in values.items())
    header += ('#include "Installation.h"\n#define RIDEN_ADMIN_PASSWORD riden::adminPassword()\n'
               '#define RIDEN_OTA_PASSWORD riden::servicePassword()\n'
               '#define RIDEN_SETUP_PASSWORD riden::setupPassword()\n')
    if args.migrate_070:
        header += '#define RIDEN_MIGRATE_070 1\n'
    if not args.distributable:
        from device_config import encode
        setup = LOCAL / 'setup-password.txt'
        if not setup.exists():
            with setup.open('x', encoding='ascii') as f:
                f.write(secrets.token_urlsafe(18))
        record = encode(password, auth['ota'], setup.read_text('ascii').strip())
        header += '#define RIDEN_PRIVATE_INSTALL {' + ','.join(map(str, record)) + '}\n'
    put(FW/'include/riden_config.h', header.encode())
    build = ('#pragma once\n#define RIDEN_VERSION "%s"\n#define RIDEN_SIM %d\n#define RIDEN_BENCH %d\n'
             % (args.version, args.simulator, args.bench))
    build += f"#define RIDEN_BAUD {args.baud or 0}\n#define RIDEN_UNIT {args.address or 1}\n"
    build += f"#define RIDEN_FIXTURE {int(args.serial_fixture)}\n"
    put(FW/'include/riden_build.h', build.encode())
    from web_bundle import render_web
    data = gzip.compress(render_web(ROOT).encode(), mtime=0)
    put(FW/'include/riden_web.h', ('#pragma once\nstatic const uint8_t page[] PROGMEM = {'+
        ','.join(map(str,data))+'};\n').encode())
    return key


def main():
    global FW
    p = argparse.ArgumentParser()
    p.add_argument('version')
    p.add_argument('--migrate-070', action='store_true',
                   help='Private 0.7.0 bridge only: allow legacy Wi-Fi if new volume is occupied')
    p.add_argument('--distributable', action='store_true',
                   help='Exclude installation credentials. Requires provisioned device record.')
    p.add_argument('--release-output', type=Path, help='New isolated build output directory')
    p.add_argument('--release-public-key', type=Path, help='Trusted publisher public key (PEM)')
    p.add_argument('--check',action='store_true',help='Compile and sign without creating release files')
    p.add_argument('--control-lab', action='store_true', help='Emulator-only control self-test, no release')
    p.add_argument('--simulator',action='store_true')
    p.add_argument('--bench',action='store_true',help='Print IP over UART on bench only')
    p.add_argument('--serial-fixture', action='store_true',help='Use UART to a PC simulator on the bench')
    p.add_argument('--control', choices=('off', 'set', 'full'),
                   help='UART capabilities: OFF only, setpoint only, or full control')
    p.add_argument('--baud',type=int,choices=(9600,19200,38400,57600,115200))
    p.add_argument('--address',type=int,choices=range(1,248),metavar='1..247')
    args = p.parse_args()
    if bool(args.release_output) != bool(args.release_public_key) or (
            args.release_output and (not args.distributable or args.check)):
        p.error('Release output and public key require each other and --distributable without --check')
    if args.release_output and args.release_output.exists():
        p.error('Release build output must not exist')
    if args.migrate_070 and (args.distributable or args.control != 'full' or args.baud != 115200 or args.address != 1):
        p.error('--migrate-070 requires a private full UART build for 115200/001')
    if args.distributable and (args.control != 'full' or args.baud != 115200 or args.address != 1):
        p.error('--distributable requires --control full --baud 115200 --address 1')
    if args.control_lab and (not args.simulator or not args.check or args.bench or args.serial_fixture or args.baud or args.address):
        p.error('--control-lab requires --simulator --check and no UART')
    env = 'control_lab' if args.control_lab else 'esp12e'
    if args.control:
        if not args.baud or args.address != 1 or args.simulator or args.bench or args.serial_fixture or args.control_lab:
            p.error('--control requires physical UART, explicit baud and address 1')
        env = 'uart_' + args.control
    if args.serial_fixture:
        if args.baud or args.address:
            p.error('Serial fixture uses a fixed 115200 baud and unit 1')
        args.baud, args.address = 115200, 1
    if bool(args.baud) != bool(args.address) or (args.baud and (args.bench or args.simulator)):
        p.error('Specify --baud and --address together, without --bench or --simulator')
    if args.release_output:
        # Use a clean project tree, separate from ordinary builds and from
        # other release attempts. Generated headers may contain local data.
        release_source = args.release_output.parent / 'release-firmware-source'
        shutil.copytree(FW, release_source, ignore=shutil.ignore_patterns(
            '.pio', 'riden_config.h', 'riden_build.h', 'riden_web.h',
            'secrets.h', 'secrets.ini', '.env', '.env.*', '*.pem', '*.key'))
        FW = release_source
    key = prepare(args)
    subprocess.run([sys.executable,'-m','platformio','run','-d',str(FW),'-e',env,'-j','6'],check=True)
    data = (FW / '.pio/build' / env / 'firmware.bin').read_bytes()
    if args.distributable:
        initial = LOCAL / 'admin-password.txt'
        setup = LOCAL / 'setup-password.txt'
        access = LOCAL / 'access.json'
        values = [file.read_text('ascii').strip() for file in (initial, setup) if file.exists()]
        if access.exists():
            values.append(json.loads(access.read_text('utf-8-sig'))['ota'])
        if any(value.encode() in data for value in values if value):
            raise SystemExit('Refusing to export installation credentials')
    data += trailer(args)
    if len(data)+260 > 0xFE000:
        raise SystemExit('Image exceeds conservative OTA limit')
    signed = sign(data, key)
    if not args.check:
        out = args.release_output or LOCAL / args.version
        out.mkdir(exist_ok=not args.release_output)
        for file, payload in [('serial.bin',data),('ota.bin',signed)]:
            path = out/file
            if path.exists() and path.read_bytes()!=payload:
                raise SystemExit('Use a new version for a different build.')
            put(path,payload)
    print('Signed size:',len(signed),'bytes')


if __name__ == '__main__':
    main()
