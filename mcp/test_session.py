import unittest
from unittest.mock import Mock
from riden_tools import STATISTICS, SYSTEM, ToolError, call
from test_riden_mcp import status


class SessionTests(unittest.TestCase):
    def setUp(self):
        self.backend = Mock()
        self.stats = dict(source="uart", samples=2, covered_ms=1100, output_ms=1000,
                          output_changes=1, mode_changes=0, gaps=0, charge_ah=0.1, energy_wh=1)
        for key in ("current_a", "voltage_v", "power_w"):
            self.stats[key] = dict(min=0, max=2, avg=1)
        self.backend.get.return_value = self.stats

    def test_stats(self):
        self.stats["password"] = "filtered"
        result = call(self.backend, "riden_statistics", {})
        self.backend.get.assert_called_once_with(STATISTICS)
        self.assertNotIn("password", result)
        self.assertFalse(result["simulated"])
        self.assertTrue(result["historical"])
        self.assertEqual(result["charge_ah"], 0.1)

    def test_empty(self):
        self.stats.update(samples=0, covered_ms=0, output_ms=0, output_changes=0, charge_ah=0, energy_wh=0)
        for key in ("current_a", "voltage_v", "power_w"):
            self.stats[key] = dict(min=None, max=None, avg=None)
        self.assertIsNone(call(self.backend, "riden_statistics", {})["current_a"]["avg"])

    def test_bad_values(self):
        for change in (dict(samples=True), dict(energy_wh=float("nan")), dict(output_ms=9000),
                       dict(power_w=dict(min=1, max=2, avg=3)), dict(voltage_v={})):
            self.backend.get.return_value = {**self.stats, **change}
            with self.assertRaises(ToolError):
                call(self.backend, "riden_statistics", {})

    def test_diagnostics(self):
        data = dict(status(age=4000), reset_reason="test", success_pct=97.5, failures=3)
        self.backend.get.return_value = data
        result = call(self.backend, "riden_diagnostics", {})
        self.backend.get.assert_called_once_with(SYSTEM)
        self.assertEqual(result["state"], "stale")
        self.assertNotIn("measurement", result)
        self.assertEqual(result["failures"], 3)
        for invalid in (-1, 200, True):
            data["success_pct"] = invalid
            with self.assertRaises(ToolError):
                call(self.backend, "riden_diagnostics", {})

    def test_no_arguments(self):
        for name in ("riden_diagnostics", "riden_statistics"):
            with self.assertRaises(ValueError):
                call(self.backend, name, {"path": "/other"})
        self.backend.get.assert_not_called()
