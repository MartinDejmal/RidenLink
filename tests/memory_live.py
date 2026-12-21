"""Read-only live acceptance of RidenLink 0.7/0.8 memory reads, with output OFF."""
import argparse
from decimal import Decimal
import ipaddress
import json
import time

import requests


LAN_NETWORKS = tuple(ipaddress.IPv4Network(network) for network in
                     ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))
PUBLIC_READS = {"status", "system", "statistics", "history", "protection",
                "capabilities", "memories", *(f"memories/{slot}" for slot in range(10))}
MEMORY_FIELDS = {"id", "voltage_mv", "current_ma", "ovp_mv", "ocp_ma", "opp_mw"}


class CheckFailed(RuntimeError):
    pass


def require(condition, label):
    if not condition:
        raise CheckFailed(label)


def lan_address(value):
    try:
        address = ipaddress.IPv4Address(value)
    except ipaddress.AddressValueError:
        raise argparse.ArgumentTypeError("Expected RFC1918 IPv4 address") from None
    if not any(address in network for network in LAN_NETWORKS):
        raise argparse.ArgumentTypeError("Expected RFC1918 IPv4 address")
    return address


def integer(value, label, maximum=0xffffffff):
    require(type(value) is int and 0 <= value <= maximum, label)
    return value


def milli(value, label):
    require(type(value) in (int, float), label)
    number = Decimal(str(value)) * 1000
    require(number.is_finite() and number >= 0 and number == number.to_integral_value(), label)
    return int(number)


def slot_value(row):
    require(isinstance(row, dict) and set(row) == MEMORY_FIELDS, "Malformed memory row")
    integer(row["id"], "Invalid memory ID", 9)
    for field in MEMORY_FIELDS - {"id"}:
        integer(row[field], f"Invalid memory field {field}")
    return row


class Device:
    def __init__(self, client, address, version):
        self.client = client
        self.base = f"http://{address}/api/v1/"
        self.version = version

    def get(self, name):
        require(name in PUBLIC_READS, "Route forbidden")
        try:
            response = self.client.get(self.base + name, timeout=(3, 5), allow_redirects=False)
        except requests.RequestException:
            raise CheckFailed(f"{name}: transport error") from None
        require(response.status_code == 200, f"{name}: HTTP {response.status_code}")
        require("no-store" in response.headers.get("Cache-Control", "").lower(),
                f"{name}: missing no-store")
        try:
            payload = response.json()
        except ValueError:
            raise CheckFailed(f"{name}: malformed JSON") from None
        require(isinstance(payload, dict), f"{name}: expected JSON object")
        require(payload.get("source") == "uart", f"{name}: expected physical UART source")
        return payload

    def status(self, name="status"):
        data = self.get(name)
        require(data.get("version") == self.version, "Unexpected firmware version")
        require(data.get("valid") is True and integer(data.get("age_ms"), "Invalid sample age") < 3000,
                f"{name}: stale or invalid sample")
        require(data.get("model_raw") == 60062 and data.get("protocol_raw") == 8
                and data.get("firmware_raw") == 142, "Unexpected RD6006 identity")
        require(data.get("poll_error") == 0, "Poller error")
        integer(data.get("sequence"), "Invalid sample sequence")
        integer(data.get("failures"), "Invalid failure counter")
        measurement = data.get("measurement")
        require(isinstance(measurement, dict) and measurement.get("output") is False,
                f"{name}: output OFF not confirmed")
        require("control" not in data, "Anonymous response exposes control context")
        return data

    def setpoint(self, data):
        measurement = data["measurement"]
        return (milli(measurement.get("set_voltage_v"), "Invalid voltage setpoint"),
                milli(measurement.get("set_current_a"), "Invalid current setpoint"))

    def protections(self):
        data = self.get("protection")
        require(data.get("valid") is True and integer(data.get("age_ms"), "Invalid protection age") < 3000,
                "Invalid or stale protection data")
        limits = data.get("limits")
        require(isinstance(limits, dict), "Missing active protection limits")
        return (milli(limits.get("ovp_v"), "Invalid OVP"),
                milli(limits.get("ocp_a"), "Invalid OCP"),
                milli(limits.get("opp_w"), "Invalid OPP"))

    def capabilities(self):
        caps = self.get("capabilities")
        require(caps.get("version") == self.version and caps.get("memory_read") is True,
                "Memory reading unavailable")
        require(all(caps.get(key) is False for key in ("memory", "memory_write", "setpoint", "output")),
                "Anonymous capability advertises a write")
        require(caps.get("read_only") is True, "Anonymous capability not read-only")

    def memories(self):
        payload = self.get("memories")
        require(set(payload) == {"source", "valid", "memories"} and payload["valid"] is True,
                "Invalid memory list result")
        rows = payload["memories"]
        require(isinstance(rows, list) and len(rows) == 10, "Incomplete memory list")
        rows = [slot_value(row) for row in rows]
        result = {row["id"]: row for row in rows}
        require(set(result) == set(range(10)), "Missing or duplicate memory ID")
        return result

    def memory(self, slot):
        payload = self.get(f"memories/{slot}")
        require(set(payload) == {"source", "valid", "memory"} and payload["valid"] is True,
                "Invalid memory detail result")
        result = slot_value(payload["memory"])
        require(result["id"] == slot, "Memory detail ID mismatch")
        return result

    def statistics(self):
        data = self.get("statistics")
        for field in ("samples", "gaps", "output_ms", "output_changes", "covered_ms"):
            integer(data.get(field), f"Invalid statistics field {field}", 2**64 - 1)
        return data

    def history(self):
        data = self.get("history")
        rows = data.get("samples")
        require(isinstance(rows, list) and 1 <= len(rows) <= 60, "Unavailable history")
        ages = []
        for row in rows:
            require(isinstance(row, dict), "Malformed history sample")
            ages.append(integer(row.get("age_ms"), "Invalid history sample age"))
        require(all(old > new for old, new in zip(ages, ages[1:])),
                "History timestamps not chronological")
        require(ages[-1] < 3000, "History newest sample is stale")
        return ages


def check(address, version):
    # No DNS, environment proxy, credentials, redirects or mutating HTTP methods.
    address = lan_address(str(address))
    require(version.startswith(("0.7.0", "0.8.0", "0.8.2")), "Expected 0.7.0, 0.8.0 or 0.8.2 candidate")
    with requests.Session() as session:
        session.trust_env = False
        session.headers.update({"Connection": "close", "Cache-Control": "no-cache",
                                "Accept": "application/json"})
        device = Device(session, address, version)
        before = device.status()
        expected_setpoint = device.setpoint(before)

        def stable_status(name="status"):
            status = device.status(name)
            require(device.setpoint(status) == expected_setpoint, "Setpoint changed during test")
            require(status["failures"] == before["failures"], "UART poll failures increased")
            return status

        try:
            device.capabilities()
            expected_protections = device.protections()
            stats_before = device.statistics()
            device.history()
            system_before = stable_status("system")

            bank = device.memories()
            m0 = bank[0]
            require((m0["voltage_mv"], m0["current_ma"]) == expected_setpoint,
                    "M0 does not equal active setpoint")
            require((m0["ovp_mv"], m0["ocp_ma"], m0["opp_mw"]) == expected_protections,
                    "M0 does not equal active protections")

            for slot in range(10):
                stable_status()
                require(device.memory(slot) == bank[slot], f"M{slot}: list/detail mismatch")
                time.sleep(0.12)

            # Observe new telemetry cycles beyond the memory reads.
            time.sleep(2.2)
            result = stable_status("system")
            require(result["sequence"] > system_before["sequence"], "UART telemetry did not advance")
            require(result.get("uptime_s", 0) >= system_before.get("uptime_s", 0), "Firmware rebooted")
            require(device.protections() == expected_protections, "Active protections changed")

            stats_after = device.statistics()
            require(stats_after["samples"] > stats_before["samples"]
                    and stats_after["covered_ms"] > stats_before["covered_ms"], "Telemetry did not advance")
            require(all(stats_after[field] == stats_before[field]
                        for field in ("gaps", "output_ms", "output_changes")),
                    "Telemetry gaps or output changes during test")
            device.history()
        finally:
            # Even a failed validation gets a final independent OFF check when reachable.
            stable_status()

        print(json.dumps({"result": "PASS", "version": version, "source": "uart",
                          "slots": 10, "output_off": True,
                          "new_samples": stats_after["samples"] - stats_before["samples"]}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", type=lan_address, help="Explicit private LAN IPv4 address")
    parser.add_argument("version", help="Exact expected installed version")
    args = parser.parse_args()
    try:
        check(args.ip, args.version)
    except CheckFailed as error:
        parser.exit(1, f"FAIL: {error}\n")
