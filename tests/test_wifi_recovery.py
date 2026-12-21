import unittest

from unittest.mock import patch

from wifi_recovery import run, verify


class WifiRecovery(unittest.TestCase):
    def setUp(self):
        self.before = dict(sequence=800, uptime_s=930, version="test", failures=1,
                           http_restarts=0, wifi_reconnects=3, ota_ready=True,
                           measurement=dict(set_voltage_v=5, set_current_a=1))
        self.after = dict(self.before, sequence=843, uptime_s=975, wifi_reconnects=4)
        self.stats = dict(output_ms=900, output_changes=2, gaps=0)

    def test_short_disconnect_requires_counter(self):
        for brief in (True, False):
            with patch("wifi_recovery.snapshot", side_effect=[self.before, self.before, self.after]), \
                    patch("wifi_recovery.read", return_value=self.stats), patch("wifi_recovery.time.sleep"), \
                    patch("builtins.print"):
                if brief:
                    run("localhost", 30, brief=True)
                else:
                    with self.assertRaisesRegex(RuntimeError, "too brief"):
                        run("localhost", 30)

    def test_existing_counts_not_reset(self):
        verify(self.before, self.after, self.stats, self.stats)

    def test_reject_incomplete_recovery(self):
        for changed in (dict(ota_ready=False), dict(wifi_reconnects=3), dict(failures=2),
                        dict(http_restarts=1), dict(sequence=1), dict(uptime_s=10),
                        dict(measurement=dict(set_voltage_v=7, set_current_a=1))):
            with self.subTest(changed=changed), self.assertRaises(RuntimeError):
                verify(self.before, dict(self.after, **changed), self.stats, self.stats)

    def test_reject_gaps_or_output_change(self):
        for k in self.stats:
            with self.subTest(field=k), self.assertRaises(RuntimeError):
                verify(self.before, self.after, self.stats, dict(self.stats, **{k: self.stats[k]+1}))
