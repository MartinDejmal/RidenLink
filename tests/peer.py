"""Read-only MCP comparison on another LAN host. Python 3.9+, no packages."""
import argparse
import http.client
import ipaddress
import json
from pathlib import Path
import secrets
import statistics
import sys
import threading
import time

if Path(__file__).name != "__main__.py":  # A zipapp already contains the two modules.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "mcp"))
from riden_mcp import Backend, Server


class Probe(Backend):
    def __init__(self, base):
        super().__init__(base)
        self.errors = []

    def _transport_error(self, stage, exc):
        self.errors.append([stage, type(exc).__name__])


def run(ip, rounds):
    backend = Probe("http://" + str(ip))
    key = secrets.token_hex(24)
    timings = []
    with Server(("127.0.0.1", 0), key, backend) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()

        def rpc(name, seq):
            args = {"limit": 60} if name == "history" else {}
            body = json.dumps({"jsonrpc": "2.0", "id": seq, "method": "tools/call",
                               "params": {"name": "riden_" + name, "arguments": args}})
            conn = http.client.HTTPConnection(*server.server_address, timeout=9)
            try:
                conn.request("POST", "/mcp", body, {"Authorization": "Bearer " + key,
                             "Content-Type": "application/json", "Accept": "application/json, text/event-stream",
                             "MCP-Protocol-Version": "2025-11-25"})
                response = conn.getresponse()
                message = json.loads(response.read())
                if response.status != 200 or message.get("id") != seq or message.get("result", {}).get("isError"):
                    raise RuntimeError("RPC failed")
                data = message["result"]["structuredContent"]
                if data["source"] != "uart" or not data.get("valid", True):
                    raise RuntimeError("No current UART data")
                return data
            finally:
                conn.close()

        try:
            first = rpc("diagnostics", 0)
            if first["model_raw"] != 60062 or first["protocol_raw"] != 8:
                raise RuntimeError("Unexpected device")
            print("start", first["version"], first["sequence"], flush=True)
            names = ("measure", "status", "statistics", "protection", "history", "diagnostics")
            last = first
            gaps = None
            for i in range(rounds):
                time.sleep(2)
                name = names[i % len(names)]
                count = len(backend.errors)
                start = time.monotonic()
                data = rpc(name, i + 1)
                timings.append(round((time.monotonic() - start) * 1000))
                if len(backend.errors) != count:
                    print("retry", i + 1, name, backend.errors[count:], timings[-1], flush=True)
                if name == "statistics":
                    if gaps is not None and data["gaps"] != gaps:
                        raise RuntimeError("New sample gap")
                    gaps = data["gaps"]
                if name == "diagnostics":
                    if data["sequence"] <= last["sequence"] or data["uptime_s"] <= last["uptime_s"] or any(
                            data[k] != first[k] for k in ("version", "failures", "wifi_reconnects", "http_restarts")):
                        raise RuntimeError("Device continuity check failed")
                    last = data
            print("PASS", len(timings), "calls, retries", len(backend.errors), "median/p95/max ms",
                  statistics.median(timings), sorted(timings)[(95*len(timings)-1)//100], max(timings),
                  "sequence", last["sequence"], "gaps", gaps)
        finally:
            server.shutdown()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", type=ipaddress.IPv4Address)
    parser.add_argument("--rounds", type=int, default=144)
    args = parser.parse_args()
    if not any(args.ip in ipaddress.ip_network(net) for net in ("192.168.0.0/16", "10.0.0.0/8", "172.16.0.0/12")):
        parser.error("Expected private LAN address")
    if not 6 <= args.rounds <= 1800 or args.rounds % 6:
        parser.error("Expected a multiple of six from 6 to 1800")
    run(args.ip, args.rounds)
