import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import rsa

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build
import release
from package_firmware import expected_trailer


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.output = self.root / 'release'
        self.key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        self.pem = self.key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
        self.version = '0.8.2'
        for name, result in [('desktop_public_key', self.pem), ('preflight', None),
                             ('verify_desktop', None)]:
            mock = patch.object(release, name, return_value=result)
            self.addCleanup(mock.stop)
            setattr(self, name, mock.start())

    def images(self, version, directory, public_key, *, actual_version=None, bad_signature=False):
        self.assertEqual(public_key.read_bytes(), self.pem)
        directory.mkdir()
        image = b'\xe9' + b'firmware-test' * 30 + expected_trailer(actual_version or version)
        ota = build.sign(image, self.key)
        if bad_signature:
            ota = ota[:-5] + bytes([ota[-5] ^ 1]) + ota[-4:]
        (directory / 'serial.bin').write_bytes(image)
        (directory / 'ota.bin').write_bytes(ota)

    def test_success_and_exclusive_output(self):
        with patch.object(release, 'build_release', side_effect=self.images) as sign:
            release.prepare(self.version, self.output)
            self.preflight.assert_called_once()
            sign.assert_called_once()
            self.verify_desktop.assert_called_once()
            files = sorted(path.name for path in self.output.iterdir())
            self.assertEqual(files, ['RELEASE-NOTES.md', 'SHA256SUMS', 'manifest.json',
                                     'ridenlink-0.8.2-esp8266-factory.bin',
                                     'ridenlink-0.8.2-esp8266-ota.bin'])
            manifest = json.loads((self.output / 'manifest.json').read_text())
            self.assertEqual(manifest['version'], self.version)
            for name, entry in manifest['artifacts'].items():
                self.assertEqual(hashlib.sha256((self.output / name).read_bytes()).hexdigest(),
                                 entry['sha256'])
            hashes = (self.output / 'SHA256SUMS').read_bytes()
            with self.assertRaises(FileExistsError):
                release.prepare(self.version, self.output)
            self.assertEqual((self.output / 'SHA256SUMS').read_bytes(), hashes)
            sign.assert_called_once()
        self.assertEqual(list(self.root.iterdir()), [self.output])

    def test_failed_preflight_never_builds(self):
        self.preflight.side_effect = subprocess.CalledProcessError(1, 'host test')
        with patch.object(release, 'build_release') as sign:
            with self.assertRaises(subprocess.CalledProcessError):
                release.prepare(self.version, self.output)
            sign.assert_not_called()
        self.assertEqual(list(self.root.iterdir()), [])

    def test_bad_signature_and_wrong_version_leave_no_release(self):
        for options, error in [({'bad_signature': True}, InvalidSignature),
                               ({'actual_version': '0.8.1'}, ValueError)]:
            with self.subTest(options=options), patch.object(
                    release, 'build_release', side_effect=lambda *args: self.images(*args, **options)):
                with self.assertRaises(error):
                    release.prepare(self.version, self.output)
            self.assertEqual(list(self.root.iterdir()), [])
        self.verify_desktop.assert_not_called()

    def test_preexisting_lock_never_builds(self):
        lock = self.root / 'release.preparing'
        lock.touch()
        with patch.object(release, 'build_release') as sign:
            with self.assertRaises(FileExistsError):
                release.prepare(self.version, self.output)
            sign.assert_not_called()
        self.assertEqual(list(self.root.iterdir()), [lock])

    @patch.dict('os.environ', {}, clear=True)
    def test_release_builder_refuses_missing_or_wrong_private_key(self):
        trusted_key = self.root / 'trusted.pem'
        trusted_key.write_bytes(self.pem)
        local = self.root / 'isolated-local'
        local.mkdir()
        args = argparse.Namespace(version=self.version, release_public_key=trusted_key)
        with patch.object(build, 'LOCAL', local), patch.object(build, 'credentials') as credentials:
            with self.assertRaises(FileNotFoundError):
                build.prepare(args)
            self.assertEqual(list(local.iterdir()), [])
            private_key = local / 'signing.pem'
            foreign_key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
            original = foreign_key.private_bytes(serialization.Encoding.PEM,
                          serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
            private_key.write_bytes(original)
            with self.assertRaisesRegex(SystemExit, 'Publisher key does not match'):
                build.prepare(args)
            self.assertEqual(private_key.read_bytes(), original)
            external = self.root / 'external.pem'
            with patch.dict('os.environ', {'RIDEN_RELEASE_KEY_FILE': str(external)}):
                with self.assertRaises(FileNotFoundError):
                    build.prepare(args)
                external.write_bytes(original)
                with self.assertRaisesRegex(SystemExit, 'Publisher key does not match'):
                    build.prepare(args)
                self.assertEqual(external.read_bytes(), original)
            credentials.assert_not_called()

    def test_failed_desktop_verification_leaves_no_release(self):
        self.verify_desktop.side_effect = subprocess.CalledProcessError(1, 'desktop validation')
        with patch.object(release, 'build_release', side_effect=self.images):
            with self.assertRaises(subprocess.CalledProcessError):
                release.prepare(self.version, self.output)
        self.assertEqual(list(self.root.iterdir()), [])


class DesktopTrustTests(unittest.TestCase):
    def test_pinned_public_key_and_supported_version(self):
        pem = release.desktop_public_key('0.8.2')
        key = serialization.load_pem_public_key(pem)
        der = key.public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
        self.assertEqual(hashlib.sha256(der).hexdigest(),
                         'e4b98255e274fe06b1e7698973f40885445ab4e266990af6fbe039d63b710558')
        self.assertEqual(pem, release.desktop_public_key('0.9.0-rc1'))
        self.assertEqual(pem, release.desktop_public_key('0.9.0'))
        for version in ('../0.8.2', '0.10.0', '0.9.00', '0.8.02'):
            with self.assertRaises((ValueError, subprocess.CalledProcessError)):
                release.desktop_public_key(version)


if __name__ == '__main__':
    unittest.main()
