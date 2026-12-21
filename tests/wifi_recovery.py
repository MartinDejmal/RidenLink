"""Observe a manually induced outage on a private LAN. GET only, no radio control."""
import argparse
import http.client
import ipaddress
import json
import time


def read(ip, endpoint):
    client = http.client.HTTPConnection(str(ip), timeout=2)
    try:
        client.request("GET", "/api/v1/" + endpoint, headers={"Connection": "close"})
        reply = client.getresponse()
        if reply.status != 200:
            raise RuntimeError("HTTP " + str(reply.status))
        return json.loads(reply.read(16384))
    finally:
        client.close()


def snapshot(ip):
    s = read(ip, "system")
    m = s.get("measurement") or {}
    if (s["model_raw"] != 60062 or s["source"] != "uart" or not s["valid"] or s["age_ms"] >= 3000
            or m["output"] is not False or m["protection"] or
            any(m[k] != 0 for k in ("voltage_v", "current_a", "power_w"))):
        raise RuntimeError("Expected fresh RD6006, OFF and zero readings")
    return s


def verify(before, after, initial, final):
    if after["sequence"] <= before["sequence"] or after["uptime_s"] <= before["uptime_s"]:
        raise RuntimeError("No continuous sampling")
    for key in ("version", "failures", "http_restarts"):
        if before[key] != after[key]:
            raise RuntimeError("Changed " + key)
    for key in ("set_voltage_v", "set_current_a"):
        if before["measurement"][key] != after["measurement"][key]:
            raise RuntimeError("Changed " + key)
    for key in ("output_ms", "output_changes", "gaps"):
        if initial[key] != final[key]:
            raise RuntimeError("Changed " + key)
    if not after["ota_ready"] or after["wifi_reconnects"] <= before["wifi_reconnects"]:
        raise RuntimeError("Physical Wi-Fi reconnect and OTA readiness not confirmed")


def run(ip, seconds, brief=False):
    before = snapshot(ip)
    initial = read(ip, "statistics")
    start = time.monotonic()
    lost = None
    previous_ok = start
    print("READY", before["version"], before["sequence"], before["wifi_reconnects"], flush=True)
    while time.monotonic() - start < seconds:
        time.sleep(2)
        try:
            after = snapshot(ip)
            now = time.monotonic()
            if after["sequence"] < before["sequence"] or after["uptime_s"] < before["uptime_s"]:
                raise RuntimeError("Device restarted")
            if after["wifi_reconnects"] == before["wifi_reconnects"]:
                previous_ok, lost = now, None
                continue
            if not after["ota_ready"]:
                continue
            if not brief and (lost is None or now - lost < 15):
                raise RuntimeError("Reconnect too brief for long outage test")
            final = read(ip, "statistics")
        except (OSError, http.client.HTTPException):
            if lost is None:
                lost = time.monotonic()
                print("Unavailable", round(lost-start, 1), flush=True)
            continue
        verify(before, after, initial, final)
        print("PASS seconds between valid reads", round(now-previous_ok, 1), "sequence", after["sequence"],
              "reconnects", after["wifi_reconnects"] - before["wifi_reconnects"])
        return
    raise RuntimeError("Outage and recovery not observed within test window")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", type=ipaddress.IPv4Address)
    parser.add_argument("--seconds", type=int, default=300)
    parser.add_argument("--brief", action="store_true", help="Allow a reconnect between polls")
    args = parser.parse_args()
    if not any(args.ip in ipaddress.ip_network(net) for net in ("192.168.0.0/16", "10.0.0.0/8", "172.16.0.0/12")):
        parser.error("Expected private LAN address")
    if not 30 <= args.seconds <= 1800:
        parser.error("Expected 30 to 1800 seconds")
    run(args.ip, args.seconds, args.brief)
