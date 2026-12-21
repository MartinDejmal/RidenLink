import sys
from pathlib import Path
import unittest
from cryptography.exceptions import InvalidSignature
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from build import rsa,sign
from deploy import check_target, verify


class ReleaseTests(unittest.TestCase):
    def test_web_bundle_matches_desktop(self):
        import subprocess
        from web_bundle import render_web
        root = Path(__file__).resolve().parents[1]
        html = render_web(root)
        desktop = subprocess.check_output(
            ['node', '-e', "process.stdout.write(require('./web/bundle.cjs').renderWeb())"], cwd=root)
        self.assertEqual(html.encode(), desktop)
        self.assertEqual(html.count('<script>'), 1)
        self.assertNotIn('@profiles-', html)

    def test_isolated_bench_cannot_override_uart(self):
        for source in ('disabled', 'simulator'):
            target = dict(version='0.4.0', source=source, ota_ready=True)
            with self.assertRaises(SystemExit):
                check_target(target, '0.5.0', True)
            check_target(target, '0.5.0', False, isolated_bench=True)
        with self.assertRaises(SystemExit):
            check_target(dict(source='uart', ota_ready=True), '0.5.0', False, isolated_bench=True)

    def test_installed_ota_requires_valid_zero(self):
        measurement = dict(output=False, voltage_v=0.0, current_a=0, power_w=0)
        current = dict(version='0.4.0', source='uart', model_raw=60062, ota_ready=True,
                       valid=True, age_ms=200, measurement=measurement)
        check_target(current, '0.5.0', True)
        with self.assertRaises(SystemExit):
            check_target(current, '0.5.0', False)
        for invalid in [dict(model_raw=60061), dict(source='unknown'), dict(valid=False),
                        dict(age_ms=3000), dict(age_ms=None), dict(measurement=None),
                        dict(ota_ready=False), dict(version='0.5.0')]:
            with self.assertRaises(SystemExit):
                check_target({**current, **invalid}, '0.5.0', True)
        for change in [dict(output=True), dict(voltage_v=0.01), dict(power_w=False),
                       dict(current_a=None), dict(output=0), dict(power_w=0.1)]:
            with self.assertRaises(SystemExit):
                check_target(dict(current, measurement={**measurement, **change}), '0.5.0', True)

    def test_lab_requires_simulator_check_without_uart(self):
        import subprocess
        build = Path(__file__).resolve().parents[1] / 'tools/build.py'
        for flags in ([], ['--simulator'], ['--check'], ['--check', '--simulator', '--bench'],
                      ['--check', '--simulator', '--serial-fixture'],
                      ['--check', '--simulator', '--baud', '115200', '--address', '1']):
            result = subprocess.run([sys.executable, build, 'test', '--control-lab', *flags],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn('--control-lab requires', result.stderr)

    def test_no_live_output_exception_for_old_versions(self):
        for version in ('0.6.0-rc1', '0.6.0-rc2a', '0.6.0-rc3'):
            target = dict(version=version, source='uart', model_raw=60062, ota_ready=True,
                          valid=True, age_ms=200, measurement=dict(output=True, voltage_v=5,
                          current_a=.1, power_w=.5))
            with self.assertRaises(SystemExit):
                check_target(target, '0.6.0', True)

    def test_signing(self):
        key = rsa.generate_private_key(public_exponent=65537,key_size=2048)
        public = key.public_key()
        body = b'RidenLink' * 1024
        blob = sign(body,key)
        self.assertEqual(body,verify(blob,public))
        for bad in [body,blob[:-1],b'X'+blob[1:],blob[:-5]+b'\0'*5]:
            with self.assertRaises((InvalidSignature, ValueError)):
                verify(bad,public)
        other = rsa.generate_private_key(public_exponent=65537,key_size=2048)
        with self.assertRaises(InvalidSignature):
            verify(blob,other.public_key())


if __name__=='__main__':
    unittest.main()
