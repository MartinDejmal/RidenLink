import base64
import errno
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import threading
import unittest
from unittest.mock import Mock, patch

from riden_mcp import Server
from riden_tools import Backend, HISTORY, MEMORIES, MEMORY_PATHS, STATUS, SYSTEM, TOOLS, ToolError, call


SAMPLE = {
    "voltage_v": 12.0, "current_a": 0.5, "power_w": 6.0,
    "set_voltage_v": 12.0, "set_current_a": 1.0, "input_v": 36.0,
    "temperature_c": 27, "mode": "CV", "output": True, "protection": 0,
}


def status(source="simulator", age=100, valid=True, measurement=SAMPLE):
    return {"source": source, "valid": valid, "age_ms": age, "measurement": measurement, "version": "test"}


def memory_slot(slot_id):
    return {"id": slot_id, "voltage_mv": 3300, "current_ma": 1000, "ovp_mv": 4500,
            "ocp_ma": 2500, "opp_mw": 0}


def memory_bank():
    return {"source": "simulator", "valid": True, "memories": [memory_slot(i) for i in range(10)]}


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


    def test_metrics_cover_retries_success_failure_and_latency(self):
        backend = self.backend
        backend._get_once = Mock(side_effect=[TimeoutError(), {"ok": True}, ToolError("HTTP")])
        with patch("riden_tools.time.sleep"), patch("riden_tools.time.monotonic",
                                                    side_effect=[10, 10.25, 11, 11.05]):
            self.assertEqual(backend.get(STATUS), {"ok": True})
            with self.assertRaises(ToolError):
                backend.get(STATUS)
        self.assertEqual(backend.metrics(), {
            "requests": 2, "attempts": 3, "retries": 1, "successes": 1, "failures": 1,
            "inflight": 0, "latency_ms": {"last": 50.0, "max": 250.0,
                                        "avg": 150.0, "p95": 250.0, "p95_samples": 2},
        })
        with self.assertRaises(ValueError):
            backend.get("/write")
        self.assertEqual(backend.metrics()["requests"], 2)

    def test_metrics_are_thread_safe_and_percentile_is_bounded(self):
        backend = self.backend
        started = threading.Barrier(3)
        release = threading.Event()

        def respond(*_):
            started.wait(timeout=2)
            if not release.wait(timeout=2):
                raise RuntimeError("test timed out")
            return {"ok": True}

        backend._get_once = respond
        workers = [threading.Thread(target=backend.get, args=(STATUS,)) for _ in range(2)]
        for worker in workers:
            worker.start()
        try:
            started.wait(timeout=2)
            pending = backend.metrics()
            self.assertEqual(pending["inflight"], 2)
            self.assertEqual(pending["attempts"], 2)
            self.assertIsNone(pending["latency_ms"]["p95"])
        finally:
            release.set()
            for worker in workers:
                worker.join(timeout=2)
        backend._get_once = Mock(return_value={"ok": True})
        for _ in range(150):
            backend.get(STATUS)
        metrics = backend.metrics()
        self.assertEqual(metrics["requests"], 152)
        self.assertEqual(metrics["successes"], 152)
        self.assertEqual(metrics["inflight"], 0)
        self.assertEqual(metrics["latency_ms"]["p95_samples"], 128)

    def test_metrics_are_exposed_via_existing_diagnostics_tool(self):
        backend = self.backend
        backend._get_once = Mock(return_value={**status(), "reset_reason": "test"})
        result = call(backend, "riden_diagnostics", {})
        backend._get_once.assert_called_once_with(SYSTEM, 1.25)
        self.assertEqual(result["mcp_backend"]["requests"], 1)
        self.assertEqual(result["mcp_backend"]["successes"], 1)
        self.assertTrue(result["simulated"])
        self.assertEqual(len(TOOLS), 8)


class ToolTests(unittest.TestCase):
    def setUp(self):
        self.backend = Mock()
        self.backend.get.return_value = status()

    def test_split_group_diagnostics_and_legacy_compatibility(self):
        old = {**status(), "reset_reason": "test"}
        new_fields = {
            "poll_hz": 4.875, "fast_valid": True, "settings_valid": True,
            "slow_valid": False, "fast_age_ms": 40, "settings_age_ms": 200,
            "slow_age_ms": None, "heap_largest": 20480, "heap_fragmentation": 12,
            "uart_timeouts": 3, "http_max_ms": 125, "http_requests": 99,
            "http_restarts": 1, "http_queued": 2,
        }
        self.backend.get.return_value = old
        result = call(self.backend, "riden_diagnostics", {})
        self.assertTrue(result["valid"])
        self.assertFalse(set(new_fields) & set(result))
        self.backend.get.return_value = {**old, **new_fields}
        result = call(self.backend, "riden_diagnostics", {})
        self.assertEqual({key: result[key] for key in new_fields}, new_fields)
        for key, invalid in (("fast_valid", 1), ("slow_age_ms", -1),
                             ("poll_hz", "5"), ("poll_hz", -1),
                             ("http_queued", False), ("uart_timeouts", -2)):
            with self.subTest(key=key):
                self.backend.get.return_value = {**old, **new_fields, key: invalid}
                with self.assertRaises(ToolError):
                    call(self.backend, "riden_diagnostics", {})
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


class MemoryTests(unittest.TestCase):
    def setUp(self):
        self.backend = Mock()

    def test_strict_ids_before_backend(self):
        for arguments in ({}, {"id": True}, {"id": -1}, {"id": 10}, {"id": 1.0},
                          {"id": "1"}, {"id": "0/../status"}, {"id": 0, "extra": 1}):
            with self.subTest(arguments=arguments), self.assertRaises(ValueError):
                call(self.backend, "riden_get_memory", arguments)
        with self.assertRaises(ValueError):
            call(self.backend, "riden_list_memories", {"id": 1})
        self.backend.get.assert_not_called()

    def test_full_bank_sorted_and_simulation_explicit(self):
        data = memory_bank()
        data["memories"].reverse()
        self.backend.get.return_value = data
        result = call(self.backend, "riden_list_memories", {})
        self.assertEqual(result, {**memory_bank(), "simulated": True})
        self.backend.get.assert_called_once_with(MEMORIES)

    def test_all_ten_details_accepted_individually(self):
        for slot_id in range(10):
            data = {"source": "uart", "valid": True, "memory": memory_slot(slot_id)}
            self.backend.get.return_value = data
            result = call(self.backend, "riden_get_memory", {"id": slot_id})
            self.assertEqual(result, {**data, "simulated": False})
            self.backend.get.assert_called_with(f"{MEMORIES}/{slot_id}")

    def test_bad_envelope_is_rejected(self):
        for change in ({"source": "disabled"}, {"source": "other"}, {"valid": False},
                       {"valid": 1}, {"age_ms": 4000}, {"memory": memory_slot(0)}):
            with self.subTest(change=change), self.assertRaises(ToolError):
                self.backend.get.return_value = {**memory_bank(), **change}
                call(self.backend, "riden_list_memories", {})

    def test_bad_list_is_rejected(self):
        slots = memory_bank()["memories"]
        for malformed in (slots[:9], slots + [memory_slot(10)], slots[:9] + [slots[0]],
                          slots[:9] + [memory_slot(10)], {"0": slots[0]}, None):
            with self.subTest(malformed=malformed), self.assertRaises(ToolError):
                self.backend.get.return_value = {**memory_bank(), "memories": malformed}
                call(self.backend, "riden_list_memories", {})

    def test_missing_extra_or_invalid_row_fields_are_rejected(self):
        cases = [
            {"id": False}, {"id": 3}, {"voltage_mv": -1}, {"current_ma": 1.5},
            {"ovp_mv": None}, {"ocp_ma": True}, {"opp_mw": 2**32},
            {"opp_mw": "0"}, {"unexpected": 0},
        ]
        for change in cases:
            row = {**memory_slot(0), **change}
            with self.subTest(change=change), self.assertRaises(ToolError):
                self.backend.get.return_value = {"source": "uart", "valid": True, "memory": row}
                call(self.backend, "riden_get_memory", {"id": 0})
        row = memory_slot(0)
        del row["opp_mw"]
        self.backend.get.return_value = {"source": "uart", "valid": True, "memory": row}
        with self.assertRaises(ToolError):
            call(self.backend, "riden_get_memory", {"id": 0})

    def test_readonly_annotations_and_required_id(self):
        tools = {tool["name"]: tool for tool in TOOLS}
        for name in ("riden_list_memories", "riden_get_memory"):
            tool = tools[name]
            self.assertTrue(tool["annotations"]["readOnlyHint"])
            self.assertFalse(tool["annotations"]["destructiveHint"])
            self.assertFalse(tool["inputSchema"]["additionalProperties"])
        self.assertEqual(tools["riden_get_memory"]["inputSchema"]["required"], ["id"])

    def test_fixed_paths(self):
        backend = Backend("http://127.0.0.1")
        backend._get_once = Mock()
        for path in (MEMORIES, *MEMORY_PATHS):
            backend.get(path)
            backend._get_once.assert_called_with(path, 1.25)
        backend._get_once.reset_mock()
        for path in (f"{MEMORIES}/10", f"{MEMORIES}/01", f"{MEMORIES}/true",
                     f"{MEMORIES}/0?x=1", f"{MEMORIES}/0/../1", f"{MEMORIES}/%30",
                     f"{MEMORIES}/1/", f"{MEMORIES}/write"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                backend.get(path)
        backend._get_once.assert_not_called()


class MockApi(BaseHTTPRequestHandler):
    requests = []

    def log_message(self, *_):
        pass

    def do_GET(self):
        self.requests.append((self.path, self.headers.get("Authorization")))
        if self.headers.get("Authorization") != "Basic " + base64.b64encode(b"riden:fixture-secret").decode():
            self.send_error(401)
            return
        if self.path == MEMORIES:
            payload = memory_bank()
        elif self.path in MEMORY_PATHS:
            payload = {"source": "simulator", "valid": True,
                       "memory": memory_slot(MEMORY_PATHS.index(self.path))}
        else:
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
                          "riden_statistics", "riden_diagnostics", "riden_list_memories", "riden_get_memory"})
        code, result = self.rpc("tools/call", {"name": "riden_measure"})
        self.assertEqual(code, 200)
        self.assertFalse(result["result"]["isError"])
        self.assertTrue(result["result"]["structuredContent"]["simulated"])
        self.assertEqual(MockApi.requests, [(STATUS, "Basic " + base64.b64encode(b"riden:fixture-secret").decode())])
        code, result = self.rpc("tools/call", {"name": "riden_history"})
        self.assertEqual(code, 200)
        self.assertTrue(result["result"]["structuredContent"]["historical"])
        self.assertEqual(MockApi.requests[-1][0], HISTORY)

    def test_memory_rpc_uses_only_fixed_get_paths(self):
        code, result = self.rpc("tools/call", {"name": "riden_list_memories"})
        self.assertEqual(code, 200)
        self.assertEqual(result["result"]["structuredContent"]["memories"], memory_bank()["memories"])
        code, result = self.rpc("tools/call", {"name": "riden_get_memory", "arguments": {"id": 9}})
        self.assertEqual(code, 200)
        self.assertEqual(result["result"]["structuredContent"]["memory"], memory_slot(9))
        code, result = self.rpc("tools/call", {"name": "riden_get_memory", "arguments": {"id": True}})
        self.assertEqual(code, 200)
        self.assertEqual(result["error"]["code"], -32602)
        self.assertEqual([path for path, _ in MockApi.requests], [MEMORIES, f"{MEMORIES}/9"])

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
