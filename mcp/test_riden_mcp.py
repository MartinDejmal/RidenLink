import base64
import errno
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import threading
import unittest
from unittest.mock import Mock

from riden_mcp import Server
from riden_tools import Backend, HISTORY, STATUS, ToolError, call


SAMPLE = {
    "voltage_v": 12.0, "current_a": 0.5, "power_w": 6.0,
    "set_voltage_v": 12.0, "set_current_a": 1.0, "input_v": 36.0,
    "temperature_c": 27, "mode": "CV", "output": True, "protection": 0,
}


def status(source="simulator", age=100, valid=True, measurement=SAMPLE):
    return {"source": source, "valid": valid, "age_ms": age, "measurement": measurement, "version": "test"}


def history_sample(age):
    return {"age_ms": age, "voltage_v": 12, "current_a": 0.5, "power_w": 6}


class RetryTests(unittest.TestCase):
    def setUp(self):
        self.backend = Backend('http://127.0.0.1')
        self.first, self.second = Mock(), Mock()
        self.factory = Mock(side_effect=[self.first, self.second])
        self.backend._connection_type = self.factory

    def test_timeout_recovers_on_fresh_get(self):
        self.first.getresponse.side_effect = TimeoutError()
        response = self.second.getresponse.return_value
        response.status = 200
        response.read.return_value = b'{"ok":true}'
        self.assertEqual(self.backend.get(STATUS), {'ok': True})
        for connection in [self.first, self.second]:
            self.assertEqual(connection.request.call_args.args, ('GET', STATUS))
            connection.close.assert_called_once()
        self.assertEqual(self.factory.call_args.kwargs['timeout'], 1)

    def test_buffer_pressure_retries_only_once(self):
        for code in (10055, errno.ENOBUFS):
            backend = Backend('http://127.0.0.1')
            backend._connection_type = Mock(side_effect=OSError(code, 'buffer'))
            backend._transport_error = Mock()
            with self.assertRaises(ToolError):
                backend.get(STATUS)
            self.assertEqual(backend._connection_type.call_count, 2)
            self.assertEqual(backend._transport_error.call_args.args[0], 'create')

    def test_denied_socket_not_retried(self):
        self.first.connect.side_effect = PermissionError()
        with self.assertRaises(ToolError):
            self.backend.get(STATUS)
        self.factory.assert_called_once()

    def test_retry_exhausted(self):
        self.first.getresponse.side_effect = http.client.RemoteDisconnected()
        self.second.getresponse.side_effect = TimeoutError()
        with self.assertRaises(ToolError):
            self.backend.get(HISTORY)
        self.assertEqual(self.factory.call_count, 2)

    def test_no_retry_for_access_denied_or_malformed_json(self):
        for status_code in (403, 500, 200):
            self.backend._connection_type = Mock(return_value=self.first)
            response = self.first.getresponse.return_value
            response.status = status_code
            response.read.return_value = b'{'
            with self.assertRaises(ToolError):
                self.backend.get(STATUS)
            self.backend._connection_type.assert_called_once()


class ToolTests(unittest.TestCase):
    def setUp(self):
        self.backend = Mock()
        self.backend.get.return_value = status()

    def test_simulator_and_uart_are_explicit(self):
        for name in ("riden_status", "riden_measure", "riden_protection"):
            with self.subTest(name=name):
                self.assertTrue(call(self.backend, name, {})["simulated"])
        self.backend.get.return_value = status(source="uart")
        measured = call(self.backend, "riden_measure", {})
        self.assertFalse(measured["simulated"])
        self.assertEqual(measured["measurement"]["voltage_v"], 12)
        self.assertEqual(call(self.backend, "riden_protection", {})["protection"], 0)
        self.backend.get.assert_called_with(STATUS)

    def test_old_invalid_disabled_unknown_never_expose_current_values(self):
        for data, state in (
            (status(age=3000), "stale"), (status(age=100, valid=False), "invalid"),
            (status(source="disabled", age=None, measurement=None, valid=False), "unavailable"),
            (status(source="other"), "unavailable"),
        ):
            with self.subTest(state=state):
                self.backend.get.return_value = data
                self.assertFalse(call(self.backend, "riden_status", {})["valid"])
                measured = call(self.backend, "riden_measure", {})
                self.assertEqual(measured["state"], state)
                self.assertIsNone(measured["measurement"])
                self.assertIsNone(call(self.backend, "riden_protection", {})["protection"])

    def test_history_is_historical_even_for_recent_samples(self):
        self.backend.get.return_value = {"source": "simulator", "samples": [history_sample(age) for age in (100, 4000, 300)]}
        result = call(self.backend, "riden_history", {"limit": 2})
        self.assertTrue(result["simulated"])
        self.assertTrue(result["historical"])
        self.assertEqual([sample["age_ms"] for sample in result["samples"]], [300, 100])
        self.backend.get.assert_called_once_with(HISTORY)

    def test_bad_arguments_are_rejected_before_backend(self):
        for name, args in (("riden_measure", {"command": "write"}), ("riden_history", {"limit": True}),
                           ("riden_history", {"limit": 241}), ("riden_write", {})):
            with self.assertRaises(ValueError):
                call(self.backend, name, args)
        self.backend.get.assert_not_called()

    def test_malformed_data_is_an_error(self):
        self.backend.get.return_value = status(measurement={**SAMPLE, "voltage_v": "12"})
        with self.assertRaises(ToolError):
            call(self.backend, "riden_measure", {})
        self.backend.get.return_value = status(measurement={**SAMPLE, "protection": True})
        with self.assertRaises(ToolError):
            call(self.backend, "riden_protection", {})


class MockApi(BaseHTTPRequestHandler):
    requests = []

    def log_message(self, *_):
        pass

    def do_GET(self):
        self.requests.append((self.path, self.headers.get("Authorization")))
        if self.headers.get("Authorization") != "Basic " + base64.b64encode(b"riden:fixture-secret").decode():
            self.send_error(401)
            return
        payload = status() if self.path == STATUS else {"source": "simulator", "samples": []}
        body = json.dumps(payload).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


class TransportTests(unittest.TestCase):
    def setUp(self):
        MockApi.requests.clear()
        self.api = ThreadingHTTPServer(("127.0.0.1", 0), MockApi)
        self.addCleanup(self.api.server_close)
        threading.Thread(target=self.api.serve_forever, daemon=True).start()
        self.addCleanup(self.api.shutdown)
        self.url = f"http://127.0.0.1:{self.api.server_port}"
        self.backend = Backend(self.url, "fixture-secret")
        self.server = Server(("127.0.0.1", 0), "mcp-test-key", self.backend)
        self.addCleanup(self.server.server_close)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.shutdown)

    def rpc(self, method, params=None, key="mcp-test-key", **headers):
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=2)
        try:
            request = {"jsonrpc": "2.0", "id": 1, "method": method, "params": params or {}}
            connection.request("POST", "/mcp", json.dumps(request), {
                "Authorization": f"Bearer {key}", "Content-Type": "application/json",
                "MCP-Protocol-Version": "2025-11-25", **headers,
            })
            response = connection.getresponse()
            return response.status, json.loads(response.read())
        finally:
            connection.close()

    def test_public_and_optional_key_headers(self):
        for backend, expected in [(Backend(self.url), None),
                                  (Backend(self.url, api_key='a'*64), 'Bearer '+'a'*64)]:
            # This legacy mock requires Basic. Verify what was sent on wire.
            with self.assertRaises(ToolError):
                backend.get(STATUS)
            self.assertEqual(MockApi.requests[-1], (STATUS, expected))
        with self.assertRaises(ValueError):
            Backend(self.url, 'legacy', api_key='a'*64)

    def test_custom_legacy_user(self):
        with self.assertRaises(ToolError):
            Backend(self.url, 'fixture-secret', username='legacy').get(STATUS)
        expected = 'Basic ' + base64.b64encode(b'legacy:fixture-secret').decode()
        self.assertEqual(MockApi.requests[-1], (STATUS, expected))
        with self.assertRaises(ValueError):
            Backend(self.url, 'fixture-secret', username='bad:user')

    def test_rpc_recovers_after_outage(self):
        original = self.backend._connection_type
        self.backend._connection_type = Mock(side_effect=ConnectionRefusedError())
        try:
            _, result = self.rpc("tools/call", {"name": "riden_measure"})
            self.assertTrue(result["result"]["isError"])
            self.assertNotIn("structuredContent", result["result"])
            self.assertEqual(self.backend._connection_type.call_count, 2)
        finally:
            self.backend._connection_type = original
        _, result = self.rpc("tools/call", {"name": "riden_measure"})
        self.assertTrue(result["result"]["structuredContent"]["valid"])

    def test_rpc_and_basic_auth(self):
        _, initialized = self.rpc("initialize", {"protocolVersion": "2025-11-25"})
        self.assertEqual(initialized["result"]["serverInfo"]["name"], "riden-link")
        _, listed = self.rpc("tools/list")
        self.assertEqual({tool["name"] for tool in listed["result"]["tools"]},
                         {"riden_status", "riden_measure", "riden_history", "riden_protection",
                          "riden_statistics", "riden_diagnostics"})
        code, result = self.rpc("tools/call", {"name": "riden_measure"})
        self.assertEqual(code, 200)
        self.assertFalse(result["result"]["isError"])
        self.assertTrue(result["result"]["structuredContent"]["simulated"])
        self.assertEqual(MockApi.requests, [(STATUS, "Basic " + base64.b64encode(b"riden:fixture-secret").decode())])
        code, result = self.rpc("tools/call", {"name": "riden_history"})
        self.assertEqual(code, 200)
        self.assertTrue(result["result"]["structuredContent"]["historical"])
        self.assertEqual(MockApi.requests[-1][0], HISTORY)

    def test_authorization_and_origin_before_device_access(self):
        self.assertEqual(self.rpc("tools/call", {"name": "riden_status"}, key="wrong")[0], 401)
        self.assertEqual(self.rpc("tools/call", {"name": "riden_status"}, Origin="http://other")[0], 403)
        self.assertEqual(MockApi.requests, [])

    def test_backend_auth_failure_and_fixed_path(self):
        bad = Backend(self.url, "wrong")
        with self.assertRaisesRegex(ToolError, "odmítlo"):
            bad.get(STATUS)
        with self.assertRaises(ValueError):
            self.backend.get("/write")


if __name__ == "__main__":
    unittest.main()
