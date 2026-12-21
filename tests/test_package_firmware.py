import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import rsa

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
sys.path.insert(0, str(TOOLS))
from build import sign
from package_firmware import expected_trailer, package


class FirmwarePackageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.input = self.directory / 'input'
        self.input.mkdir()
        self.output = self.directory / 'release'
        self.version = '0.8.0-alpha1'
        self.key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        self.public = self.directory / 'release-key.pem'
        self.public.write_bytes(self.key.public_key().public_bytes(serialization.Encoding.PEM,
                                                                    serialization.PublicFormat.SubjectPublicKeyInfo))
        self.image = b'\xe9' + b'fixture' * 40 + expected_trailer(self.version)
        self.write_images(self.image)

    def write_images(self, body, ota=None):
        (self.input / 'serial.bin').write_bytes(body)
        (self.input / 'ota.bin').write_bytes(sign(body, self.key) if ota is None else ota)

    def release(self, version=None, distributable=True):
        return package(version or self.version, self.input, self.output, self.public, distributable=distributable)

    def assert_rejected(self, version=None, distributable=True):
        with self.assertRaises((ValueError, InvalidSignature)):
            self.release(version, distributable)
        self.assertFalse(self.output.exists())

    def test_artifacts_match_signatures_and_checksums(self):
        manifest = self.release()
        names = {f'ridenlink-{self.version}-esp8266-{kind}.bin': input_name
                 for kind, input_name in [('factory', 'serial.bin'), ('ota', 'ota.bin')]}
        self.assertEqual(set(names) | {'manifest.json', 'SHA256SUMS'}, {p.name for p in self.output.iterdir()})
        self.assertEqual(manifest, json.loads((self.output / 'manifest.json').read_text('utf-8')))
        for name, original in names.items():
            data = (self.output / name).read_bytes()
            self.assertEqual(data, (self.input / original).read_bytes())
            self.assertEqual(manifest['artifacts'][name], dict(size=len(data), sha256=hashlib.sha256(data).hexdigest()))
        for line in (self.output / 'SHA256SUMS').read_text('ascii').splitlines():
            digest, name = line.split('  ')
            self.assertEqual(digest, hashlib.sha256((self.output / name).read_bytes()).hexdigest())
        self.assertTrue(manifest['distributable'])
        self.assertEqual(manifest['target'], '0,0,115200,1,0,1,1')
        with self.assertRaises(FileExistsError):
            self.release()

    def test_cli_packages_explicit_public_inputs(self):
        result = subprocess.run([sys.executable, TOOLS / 'package_firmware.py', self.version,
                                 '--distributable', '--input-dir', self.input, '--public-key', self.public,
                                 '--output-dir', self.output], capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr.decode())
        self.assertTrue((self.output / 'SHA256SUMS').is_file())

    def test_distributable_requires_explicit_flag(self):
        self.assert_rejected(distributable=False)
        result = subprocess.run([sys.executable, TOOLS / 'package_firmware.py', self.version,
                                 '--input-dir', self.input, '--public-key', self.public,
                                 '--output-dir', self.output], capture_output=True)
        self.assertEqual(result.returncode, 2)
        self.assertFalse(self.output.exists())

    def test_signed_private_wrong_target_version_padding_are_rejected(self):
        for changed in [self.image.replace(b'RIDENLINK-OTA1', b'RIDENLINK-PRV1'),
                        self.image.replace(b'0,0,115200,1,0,1,1', b'0,0,115200,1,0,0,1'),
                        self.image.replace(b'0.8.0-alpha1', b'0.8.0-alpha2'), self.image[:-1] + b'X',
                        b'\0' + self.image[1:], self.image[:-96]]:
            with self.subTest(changed=changed[-96:]):
                self.write_images(changed)
                self.assert_rejected()
        self.write_images(self.image)
        for version in ('../0.8.0', '0.8', '01.8.0', '0.8.0-01', '0.8.0-alpha1/evil', 'test'):
            self.assert_rejected(version)
        self.assert_rejected('0.8.0-alpha2')

    def test_tampering_mismatched_factory_wrong_key(self):
        blob = sign(self.image, self.key)
        self.write_images(self.image, blob[:-5] + b'\0'*5)
        self.assert_rejected()
        self.write_images(self.image + b'a', blob)
        self.assert_rejected()
        self.write_images(self.image)
        other = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        self.public.write_bytes(other.public_key().public_bytes(serialization.Encoding.PEM,
                                                                 serialization.PublicFormat.SubjectPublicKeyInfo))
        self.assert_rejected()


if __name__ == '__main__':
    unittest.main()
