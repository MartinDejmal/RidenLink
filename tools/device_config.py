"""Prepare one private record for an isolated, blank ESP8266 (4M/1M)."""
import argparse
import hashlib
from pathlib import Path
import secrets
import struct

OFFSET = 0x3C0000
RECORD = struct.Struct('<8s52s52s52s')


def encode(admin, ota, setup):
    if len(set((admin, ota, setup))) != 3:
        raise ValueError('Use independent passwords')
    for value in (admin, ota, setup):
        if not 12 <= len(value) <= 48 or not all('!' <= c <= '~' for c in value):
            raise ValueError('Expected 12 to 48 printable ASCII characters without spaces')
    data = RECORD.pack(b'RLBOOT01', admin.encode(), ota.encode(), setup.encode())
    return data + hashlib.sha256(data).digest()


def create(directory):
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    passwords = [secrets.token_urlsafe(18) for _ in range(3)]
    for name, value in zip(('admin', 'ota', 'setup'), passwords):
        (directory / (name+'-password.txt')).write_text(value, encoding='ascii')
    (directory / 'device.bin').write_bytes(encode(*passwords))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='New private directory outside the release')
    create(parser.parse_args().directory)
    print(f'Keep these files private. Device record address: {OFFSET:#x}')
