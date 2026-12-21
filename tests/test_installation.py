"""No device, no production secrets and no PlatformIO needed."""
import argparse
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build
import device_config as device
from package_firmware import expected_trailer


class Installation(unittest.TestCase):
    def test_device_file(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work) / 'device'
            device.create(folder)
            content = (folder / 'device.bin').read_bytes()
            self.assertEqual(len(content), 196)
            self.assertEqual(content[-32:], hashlib.sha256(content[:-32]).digest())
            magic, *fields = device.RECORD.unpack(content[:-32])
            self.assertEqual(magic, b'RLBOOT01')
            self.assertEqual(len(set(fields)), 3)
            for name, field in zip(('admin', 'ota', 'setup'), fields):
                self.assertEqual(field.rstrip(b'\0'), (folder / (name+'-password.txt')).read_bytes())
            with self.assertRaises(FileExistsError):
                device.create(folder)
            self.assertEqual((folder / 'device.bin').read_bytes(), content)

    def test_record_limits(self):
        for value in ('', 'unsafe value', 'a'*49, 'x'*24):
            with self.assertRaises(ValueError):
                device.encode(value, 'x'*24, 'y'*24)

    def test_target_and_distribution(self):
        args = argparse.Namespace(version='0.8.0-rc2', simulator=False, bench=False,
                                  serial_fixture=False, control='full', address=1,
                                  baud=115200, distributable=True)
        self.assertEqual(build.trailer(args), expected_trailer(args.version))
        args.distributable = False
        self.assertTrue(build.trailer(args).startswith(b'RIDENLINK-PRV1\0'))
        args.distributable = True
        for mode in ('off', 'set', None):
            args.control = mode
            self.assertNotEqual(build.trailer(args), expected_trailer(args.version))


if __name__ == '__main__':
    unittest.main()
