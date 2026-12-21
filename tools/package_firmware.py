"""Package a previously built, signed distributable ESP8266 release, offline."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from deploy import verify


TARGET = '0,0,115200,1,0,1,1'
TRAILER_SIZE = 96
MAX_IMAGE = 0xFE000
VERSION = re.compile(r'(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)'
                     r'(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?')


def expected_trailer(version):
    match = VERSION.fullmatch(version)
    if (not match or len(version) > 40 or
            any(part.isdigit() and len(part) > 1 and part.startswith('0')
                for part in (match.group(4) or '').split('.'))):
        raise ValueError('Expected a firmware-compatible SemVer version')
    metadata = f'RIDENLINK-OTA1\0{TARGET}\0{version}\0'.encode('ascii')
    return metadata.ljust(TRAILER_SIZE, b'\0')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def package(version, input_dir, output_dir, public_key, *, distributable):
    if not distributable:
        raise ValueError('Explicit --distributable is required')
    expected = expected_trailer(version)
    key = serialization.load_pem_public_key(public_key.read_bytes())
    if not isinstance(key, rsa.RSAPublicKey) or key.key_size != 2048:
        raise ValueError('Expected the trusted 2048-bit RSA release public key')
    factory = (input_dir / 'serial.bin').read_bytes()
    ota = (input_dir / 'ota.bin').read_bytes()
    if len(ota) > MAX_IMAGE or len(ota) <= TRAILER_SIZE + 260:
        raise ValueError('OTA image size is outside firmware limits')
    body = verify(ota, key)
    if body != factory:
        raise ValueError('Factory image differs from the signed OTA body')
    if body[:1] != b'\xe9' or body[-TRAILER_SIZE:] != expected:
        raise ValueError('Missing signed public ESP8266 target and version metadata')

    prefix = f'ridenlink-{version}-esp8266'
    artifacts = {prefix + '-ota.bin': ota, prefix + '-factory.bin': factory}
    fingerprint = key.public_bytes(serialization.Encoding.DER,
                                   serialization.PublicFormat.SubjectPublicKeyInfo)
    manifest = {
        'schema_version': 1,
        'version': version,
        'platform': 'esp8266',
        'target': TARGET,
        'distributable': True,
        'signature': {'algorithm': 'RSA-2048-PKCS1-v1_5-SHA256', 'public_key_sha256': sha256(fingerprint)},
        'artifacts': {name: {'size': len(data), 'sha256': sha256(data)} for name, data in artifacts.items()},
    }
    artifacts['manifest.json'] = (json.dumps(manifest, indent=2, sort_keys=True) + '\n').encode('utf-8')
    artifacts['SHA256SUMS'] = ''.join(f'{sha256(data)}  {name}\n' for name, data in artifacts.items()).encode('ascii')
    # Verify everything before creating an exclusive destination. Existing
    # release directories are never modified or silently reused.
    output_dir.mkdir(parents=False, exist_ok=False)
    for name, data in artifacts.items():
        with (output_dir / name).open('xb') as file:
            file.write(data)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('version')
    parser.add_argument('--distributable', action='store_true', required=True,
                        help='Require signed public-build metadata (build.py --distributable)')
    parser.add_argument('--input-dir', type=Path, required=True, help='Directory containing serial.bin and ota.bin')
    parser.add_argument('--public-key', type=Path, required=True, help='Trusted RSA public key in PEM format')
    parser.add_argument('--output-dir', type=Path, required=True, help='New directory for release artifacts')
    args = parser.parse_args()
    try:
        package(args.version, args.input_dir, args.output_dir, args.public_key, distributable=args.distributable)
    except (OSError, ValueError, InvalidSignature, struct.error) as error:
        parser.exit(1, f'Packaging failed: {error or "Invalid signature"}\n')
    print(f'Packaged signed public firmware {args.version} in {args.output_dir}')


if __name__ == '__main__':
    main()
