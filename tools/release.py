"""Prepare and verify a local signed firmware release. Never publish or deploy."""
import argparse
from importlib.metadata import PackageNotFoundError, version as installed_version
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from package_firmware import expected_trailer, package
from cryptography.exceptions import InvalidSignature

ROOT = Path(__file__).resolve().parents[1]


def run(command, *, cwd=ROOT, capture=False):
    env = os.environ.copy()
    # The published release test is opt-in and downloads artifacts.
    env.pop('RIDEN_TEST_LIVE_RELEASE', None)
    if command[:2] != [sys.executable, 'tools/build.py']:
        env.pop('RIDEN_RELEASE_KEY_FILE', None)
    return subprocess.run(command, cwd=cwd, env=env, check=True,
                          stdout=subprocess.PIPE if capture else None).stdout


def desktop_public_key(version):
    expected_trailer(version)
    return run(['node', '-e', """
        const { compatible, releasePublicKey } = require('./desktop/releases.cjs');
        if (!compatible(process.argv[1])) throw new Error('Unsupported desktop firmware version');
        process.stdout.write(releasePublicKey());
    """, version], capture=True)


def preflight(work):
    for line in (ROOT / 'tools/requirements.txt').read_text('ascii').splitlines():
        name, required = line.split('==')
        try:
            actual = installed_version(name)
        except PackageNotFoundError:
            raise RuntimeError(f'{name} must be installed at version {required}') from None
        if actual != required:
            raise RuntimeError(f'{name} must be version {required}')
    npm = shutil.which('npm.cmd' if os.name == 'nt' else 'npm')
    if not npm:
        raise RuntimeError('npm is required')
    run([npm, 'ls', '--depth=0'], cwd=ROOT / 'desktop')
    run([sys.executable, '-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_*.py'])
    web_tests = sorted(str(path) for path in (ROOT / 'tests/web').glob('*.test.cjs'))
    run(['node', '--test', *web_tests, 'profiles/test_library.cjs'])
    run([npm, 'test'], cwd=ROOT / 'desktop')
    # Use the same POSIX timezone tests on Windows (WSL) and Linux.
    run((['wsl.exe', '-e'] if os.name == 'nt' else []) + ['sh', 'tools/host-tests.sh'])


def build_release(version, input_dir, public_key):
    run([sys.executable, 'tools/build.py', version, '--distributable',
         '--control', 'full', '--baud', '115200', '--address', '1',
         '--release-output', str(input_dir), '--release-public-key', str(public_key)])


def verify_desktop(version, directory):
    run(['node', '-e', """
        const fs = require('node:fs');
        const path = require('node:path');
        const { compatible, verifyFirmware } = require('./desktop/releases.cjs');
        const [version, dir] = process.argv.slice(1);
        if (!compatible(version)) throw new Error('Unsupported desktop firmware version');
        const read = name => fs.readFileSync(path.join(dir, name));
        const manifest = JSON.parse(read('manifest.json').toString('utf8'));
        const prefix = 'ridenlink-' + version + '-esp8266';
        verifyFirmware(version, manifest, read(prefix + '-factory.bin'), read(prefix + '-ota.bin'));
    """, version, str(directory)])


def prepare(version, output):
    output = output.absolute()
    if output.exists() or output.is_symlink():
        raise FileExistsError(f'Release destination already exists: {output}')
    # Exclusive sibling lock protects concurrent attempts. Staging and final
    # output are on the same filesystem for the final directory rename.
    lock = output.with_name(output.name + '.preparing')
    with lock.open('x'):
        pass
    try:
        if output.exists() or output.is_symlink():
            raise FileExistsError(f'Release destination already exists: {output}')
        public_pem = desktop_public_key(version)
        with tempfile.TemporaryDirectory(prefix='.ridenlink-stage-', dir=output.parent) as temp:
            work = Path(temp)
            preflight(work)
            public_key = work / 'trusted-public.pem'
            public_key.write_bytes(public_pem)
            input_dir = work / 'firmware'
            build_release(version, input_dir, public_key)
            staged = work / 'package'
            package(version, input_dir, staged, public_key, distributable=True)
            verify_desktop(version, staged)
            (staged / 'RELEASE-NOTES.md').write_text(
                f'# RidenLink firmware {version}\n\n'
                f'Tag: v{version}\n\n'
                'ESP8266, 4 MB, UART 115200/001, distributable profile.\n\n'
                'Attach both firmware images, manifest.json and SHA256SUMS.\n'
                'Record the acceptance tests and known limitations before publication.\n',
                encoding='utf-8')
            if output.exists() or output.is_symlink():
                raise FileExistsError(f'Release destination already exists: {output}')
            staged.rename(output)
    finally:
        lock.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('version', help='Firmware version compatible with the installed desktop profile')
    parser.add_argument('--output-dir', required=True, type=Path, help='New release directory in an existing parent')
    args = parser.parse_args()
    try:
        prepare(args.version, args.output_dir)
    except (OSError, ValueError, RuntimeError, InvalidSignature, subprocess.CalledProcessError) as error:
        parser.exit(1, f'Release preparation failed: {error or "Invalid signature"}\n')
    print(f'Prepared signed firmware {args.version} in {args.output_dir}')


if __name__ == '__main__':
    main()
