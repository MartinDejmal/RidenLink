"""Čtecí nástroje MCP nad pevně nakonfigurovaným rozhraním RidenLink."""

from collections import deque
import base64
import errno
import time
import threading
import http.client
import json
import math
import socket
from urllib.parse import urlsplit


STATUS = "/api/v1/status"
HISTORY = "/api/v1/history"
SYSTEM = "/api/v1/system"
STATISTICS = "/api/v1/statistics"
MEMORIES = "/api/v1/memories"
MEMORY_PATHS = tuple(f"{MEMORIES}/{slot}" for slot in range(10))
FRESH_MS = 3000
TIMEOUT = 1.25
MAX_RESPONSE = 128 * 1024


class ToolError(RuntimeError):
    """Chyba dostupnosti nebo formátu čtecího API."""


def _tool(name, description, properties=None, required=None):
    return {
        "name": name,
        "description": description,
        "inputSchema": {
            "type": "object", "properties": properties or {}, "additionalProperties": False,
            **({"required": required} if required else {}),
        },
        "annotations": {
            "readOnlyHint": True, "destructiveHint": False,
            "idempotentHint": True, "openWorldHint": False,
        },
    }


TOOLS = [
    _tool("riden_statistics", "Souhrn relace ESP včetně mezer a energie, nikoli aktuální odečet."),
    _tool("riden_diagnostics", "Stav komunikace UART, chybovost, paměť a spojení Wi-Fi."),
    _tool("riden_status", "Stav služby, připojení, platnost a stáří vzorku, zdroj dat."),
    _tool("riden_measure", "Platné aktuální hodnoty napětí, proudu, výkonu a nastavení; označená simulace."),
    _tool("riden_history", "Historické vzorky napětí, proudu a výkonu, včetně stáří a zdroje.", {
        "limit": {"type": "integer", "minimum": 1, "maximum": 240, "default": 20},
    }),
    _tool("riden_protection", "Čtení stavu ochran pouze z platného aktuálního vzorku; označená simulace."),
    _tool("riden_list_memories", "Čtení všech místních pamětí M0–M9, včetně nastavení ochran. M0 představuje aktuální nastavení."),
    _tool("riden_get_memory", "Čtení jedné místní paměti s číslem M0–M9, včetně nastavení ochran.", {
        "id": {"type": "integer", "minimum": 0, "maximum": 9},
    }, required=["id"]),
]


def _invalid_constant(_):
    raise ValueError("Invalid JSON number")


class Backend:
    """Čtecí klient zařízení, povoluje jen výslovně vyjmenované GET cesty."""

    def __init__(self, url, password=None, *, api_key=None, username="riden"):
        try:
            parts = urlsplit(url)
            if (not isinstance(username, str) or not username or ":" in username
                    or any(not 33 <= ord(char) <= 126 for char in username)
                    or parts.scheme not in ("http", "https") or not parts.hostname
                    or parts.username is not None or parts.password is not None
                    or parts.path not in ("", "/") or parts.query or parts.fragment
                    or parts.port == 0 or any(char.isspace() for char in url)
                    or (password is not None and (not password or any(not 33 <= ord(char) <= 126 for char in password)))
                    or (api_key is not None and (password is not None or len(api_key) != 64
                        or any(c not in "0123456789abcdef" for c in api_key)))):
                raise ValueError
        except (ValueError, TypeError):
            raise ValueError("Neplatná konfigurace RidenLink API") from None
        self._connection_type = (
            http.client.HTTPSConnection if parts.scheme == "https" else http.client.HTTPConnection
        )
        self._host = parts.hostname
        self._port = parts.port
        self._metrics_lock = threading.Lock()
        self._requests = self._attempts = self._retries = 0
        self._successes = self._failures = self._inflight = 0
        self._latency_total = self._latency_max = 0.0
        self._latency_recent = deque(maxlen=128)
        self._authorization = None
        if password:
            self._authorization = "Basic " + base64.b64encode(f"{username}:{password}".encode("ascii")).decode("ascii")
        elif api_key:
            self._authorization = "Bearer " + api_key

    def get(self, path):
        if path not in (STATUS, HISTORY, SYSTEM, STATISTICS, MEMORIES, *MEMORY_PATHS):
            raise ValueError("Nepovolená cesta RidenLink API")
        start = time.monotonic()
        success = False
        with self._metrics_lock:
            self._requests += 1
            self._inflight += 1
        try:
            # Only the allowlisted GET requests above may retry. A fresh TCP
            # connection avoids reusing a broken response. Never replay HTTP errors.
            for attempt, timeout in enumerate((TIMEOUT, 1)):
                if attempt:
                    time.sleep(0.12)
                with self._metrics_lock:
                    self._attempts += 1
                    self._retries += bool(attempt)
                try:
                    result = self._get_once(path, timeout)
                    success = True
                    return result
                except (socket.timeout, TimeoutError, ConnectionError, http.client.IncompleteRead):
                    continue
                except OSError as exc:
                    if exc.errno not in (errno.ENOBUFS, 10055):
                        break
                except http.client.HTTPException:
                    break
            raise ToolError("RidenLink API nedostupné") from None
        finally:
            elapsed = (time.monotonic() - start) * 1000
            with self._metrics_lock:
                self._inflight -= 1
                self._successes += success
                self._failures += not success
                self._latency_total += elapsed
                self._latency_max = max(self._latency_max, elapsed)
                self._latency_recent.append(elapsed)

    def metrics(self):
        """Aggregate client GET outcomes, excluding credentials, paths and bodies."""
        with self._metrics_lock:
            completed = self._successes + self._failures
            recent = sorted(self._latency_recent)
            percentile = recent[math.ceil(0.95 * len(recent)) - 1] if recent else None
            return {
                "requests": self._requests,
                "attempts": self._attempts,
                "retries": self._retries,
                "successes": self._successes,
                "failures": self._failures,
                "inflight": self._inflight,
                "latency_ms": {
                    "last": round(self._latency_recent[-1], 3) if recent else None,
                    "max": round(self._latency_max, 3) if completed else None,
                    "avg": round(self._latency_total / completed, 3) if completed else None,
                    "p95": round(percentile, 3) if recent else None,
                    "p95_samples": len(recent),
                },
            }

    def _transport_error(self, stage, exc):
        """Optional diagnostic hook. Never expose request data to callers."""

    def _get_once(self, path, timeout):
        connection = None
        stage = "create"
        try:
            connection = self._connection_type(self._host, self._port, timeout=timeout)
            stage = "connect"
            connection.connect()
            stage = "send"
            headers = {"Accept": "application/json", "Cache-Control": "no-cache", "Connection": "close"}
            if self._authorization:
                headers["Authorization"] = self._authorization
            connection.request("GET", path, headers=headers)
            stage = "headers"
            response = connection.getresponse()
            if response.status in (401, 403):
                raise ToolError("RidenLink API odmítlo přístup")
            if response.status != 200:
                raise ToolError(f"RidenLink API vrátilo HTTP {response.status}")
            stage = "body"
            raw = response.read(MAX_RESPONSE + 1)
            if len(raw) > MAX_RESPONSE:
                raise ToolError("Odpověď RidenLink API příliš velká")
            data = json.loads(raw.decode("utf-8"), parse_constant=_invalid_constant)
            if not isinstance(data, dict):
                raise ToolError("Neplatný formát RidenLink API")
            return data
        except (OSError, http.client.HTTPException) as exc:
            self._transport_error(stage, exc)
            raise
        except (ValueError, UnicodeError, RecursionError):
            raise ToolError("Neplatný formát RidenLink API") from None
        finally:
            if connection is not None:
                connection.close()


def _age(value):
    return type(value) is int and value >= 0


def _number(value):
    return type(value) is int or (type(value) is float and math.isfinite(value))


def _source(data):
    source = data.get("source")
    if not isinstance(source, str) or not source:
        raise ToolError("Odpověď neobsahuje zdroj dat")
    simulated = (source == "simulator") if source in ("simulator", "uart") else None
    return {"source": source, "simulated": simulated}


def _measurement(data):
    numeric = ("voltage_v", "current_a", "power_w", "set_voltage_v", "set_current_a", "input_v", "temperature_c")
    if (not isinstance(data, dict) or any(not _number(data.get(field)) for field in numeric)
            or data.get("mode") not in ("CV", "CC") or type(data.get("output")) is not bool):
        raise ToolError("Neplatný formát měření RidenLink")
    result = {field: data[field] for field in (*numeric, "mode", "output")}
    if "external_temperature_c" in data:
        value = data["external_temperature_c"]
        if value is not None and (not _number(value) or not -10 <= value <= 100):
            raise ToolError("Neplatná externí teplota")
        result["external_temperature_c"] = value
    return result


def _snapshot(data):
    source = _source(data)
    age = data.get("age_ms")
    measurement = data.get("measurement")
    valid = data.get("valid")
    if (age is not None and not _age(age)) or type(valid) is not bool:
        raise ToolError("Neplatné stáří nebo platnost měření")
    if source["simulated"] is None or measurement is None or age is None:
        state = "unavailable"
    elif age >= FRESH_MS:
        state = "stale"
    elif not valid:
        state = "invalid"
    else:
        _measurement(measurement)
        state = "fresh"
    return {**source, "valid": state == "fresh", "age_ms": age, "state": state}


def _status(backend, name):
    data = backend.get(STATUS)
    result = _snapshot(data)
    measurement = data.get("measurement") if result["valid"] else None
    if name == "riden_status":
        for field in ("version", "uptime_s", "heap_free", "heap_min", "rssi_dbm", "ota_ready", "ota_space"):
            if field in data:
                result[field] = data[field]
    elif name == "riden_measure":
        result["measurement"] = _measurement(measurement) if measurement is not None else None
    elif name == "riden_protection":
        result["protection"] = None
        if measurement is not None:
            protection = measurement.get("protection") if isinstance(measurement, dict) else None
            if type(protection) is not int or not 0 <= protection <= 65535:
                raise ToolError("Neplatný údaj o ochraně RidenLink")
            result["protection"] = protection
    return result


def _history(backend, limit):
    data = backend.get(HISTORY)
    source = _source(data)
    samples = data.get("samples")
    if not isinstance(samples, list):
        raise ToolError("Neplatný formát historie RidenLink")
    fields = ("voltage_v", "current_a", "power_w")
    result = []
    for sample in samples:
        if (not isinstance(sample, dict) or not _age(sample.get("age_ms"))
                or any(not _number(sample.get(field)) for field in fields)):
            raise ToolError("Neplatný historický vzorek RidenLink")
        result.append({field: sample[field] for field in ("age_ms", *fields)})
    # Age is relative to the response; historical samples cannot become current values.
    result.sort(key=lambda item: item["age_ms"], reverse=True)
    return {**source, "historical": True, "samples": result[-limit:] if source["simulated"] is not None else []}


def _statistics(data):
    result = {**_source(data), "historical": True}
    for key in ("samples", "covered_ms", "output_ms", "output_changes", "mode_changes", "gaps"):
        if not _age(data.get(key)):
            raise ToolError("Neplatná statistika relace")
        result[key] = data[key]
    if result["output_ms"] > result["covered_ms"] or (result["covered_ms"] and result["samples"] < 2):
        raise ToolError("Neplatné trvání měření")
    for key in ("energy_wh", "charge_ah"):
        if not _number(data.get(key)) or data[key] < 0:
            raise ToolError("Neplatný integrál měření")
        result[key] = data[key]
    for key in ("voltage_v", "current_a", "power_w"):
        channel = data.get(key)
        if not isinstance(channel, dict):
            raise ToolError("Chybí statistika veličiny")
        result[key] = {}
        for field in ("min", "max", "avg"):
            expected = result["covered_ms" if field == "avg" else "samples"]
            if field not in channel or (not _number(channel[field]) if expected else channel[field] is not None):
                raise ToolError("Neplatný rozsah měření")
            result[key][field] = channel[field]
        if result["samples"] and (channel["min"] < 0 or channel["max"] < channel["min"]
                or (result["covered_ms"] and not channel["min"] <= channel["avg"] <= channel["max"])):
            raise ToolError("Nesouhlasí statistika veličiny")
    return result


def _diagnostics(data):
    result = _snapshot(data)
    for key in ("heap_free", "heap_min", "heap_fragmentation_pct", "heap_max_block",
                "http_requests", "http_max_ms", "http_restarts", "http_queued",
                "heap_largest", "heap_fragmentation", "uart_timeouts",
                "wifi_reconnects", "uart_baud", "unit", "sequence", "failures", "crc_errors",
                "timeouts", "cycle_min_ms", "cycle_last_ms", "cycle_max_ms", "last_error",
                "uptime_s", "protocol_raw", "model_raw", "firmware_raw"):
        if key in data:
            if not _age(data[key]):
                raise ToolError("Neplatný čítač diagnostiky")
            result[key] = data[key]
    # New split acquisition groups are optional for older firmware. A currently
    # unavailable group may report a null age, but validity must be explicit.
    for group in ("fast", "settings", "slow"):
        age_key = group + "_age_ms"
        valid_key = group + "_valid"
        if age_key in data:
            age = data[age_key]
            if age is not None and not _age(age):
                raise ToolError("Neplatné stáří skupiny měření")
            result[age_key] = age
        if valid_key in data:
            if type(data[valid_key]) is not bool:
                raise ToolError("Neplatná platnost skupiny měření")
            result[valid_key] = data[valid_key]
    if "poll_hz" in data:
        rate = data["poll_hz"]
        if rate is not None and (not _number(rate) or rate < 0):
            raise ToolError("Neplatná frekvence měření")
        result["poll_hz"] = rate
    pct = data.get("success_pct")
    if pct is not None and (not _number(pct) or not 0 <= pct <= 100):
        raise ToolError("Neplatná úspěšnost")
    for key in ("version", "reset_reason"):
        if not isinstance(data.get(key), str):
            raise ToolError("Neúplná diagnostika")
        result[key] = data[key]
    return {**result, "success_pct": pct}


def _memory(slot):
    fields = ("id", "voltage_mv", "current_ma", "ovp_mv", "ocp_ma", "opp_mw")
    if (not isinstance(slot, dict) or set(slot) != set(fields)
            or any(type(slot[field]) is not int or not 0 <= slot[field] <= 0xffffffff for field in fields)
            or not 0 <= slot["id"] <= 9):
        raise ToolError("Neplatný formát paměti RidenLink")
    return {field: slot[field] for field in fields}


def _memories(backend, slot_id=None):
    data = backend.get(MEMORIES if slot_id is None else MEMORY_PATHS[slot_id])
    field = "memories" if slot_id is None else "memory"
    if not isinstance(data, dict) or set(data) != {"source", "valid", field}:
        raise ToolError("Neplatný formát čtení pamětí RidenLink")
    source = _source(data)
    if source["simulated"] is None or data.get("valid") is not True:
        raise ToolError("Čtení paměti RidenLink je nedostupné")
    # Firmware returns a fresh read in each successful request, without age_ms.
    result = {**source, "valid": True}
    if slot_id is not None:
        slot = _memory(data.get("memory"))
        if slot["id"] != slot_id:
            raise ToolError("Nesouhlasí číslo paměti RidenLink")
        return {**result, "memory": slot}

    slots = data.get("memories")
    if not isinstance(slots, list) or len(slots) != 10:
        raise ToolError("Neúplný seznam pamětí RidenLink")
    slots = [_memory(slot) for slot in slots]
    if {slot["id"] for slot in slots} != set(range(10)):
        raise ToolError("Nesouhlasí čísla pamětí RidenLink")
    return {**result, "memories": sorted(slots, key=lambda slot: slot["id"])}


def call(backend, name, arguments):
    if not arguments and name == "riden_list_memories":
        return _memories(backend)
    if name == "riden_get_memory":
        slot_id = arguments.get("id")
        if set(arguments) != {"id"} or type(slot_id) is not int or not 0 <= slot_id <= 9:
            raise ValueError("Invalid memory id")
        return _memories(backend, slot_id)
    if not arguments and name == "riden_statistics":
        return _statistics(backend.get(STATISTICS))
    if not arguments and name == "riden_diagnostics":
        result = _diagnostics(backend.get(SYSTEM))
        if isinstance(backend, Backend):
            result["mcp_backend"] = backend.metrics()
        return result
    if name == "riden_history":
        if set(arguments) - {"limit"}:
            raise ValueError("Unknown arguments")
        limit = arguments.get("limit", 20)
        if type(limit) is not int or not 1 <= limit <= 240:
            raise ValueError("Invalid history limit")
        return _history(backend, limit)
    if arguments or name not in ("riden_status", "riden_measure", "riden_protection"):
        raise ValueError("Invalid tool arguments")
    return _status(backend, name)
