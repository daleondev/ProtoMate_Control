#!/usr/bin/env python3
"""Verify sample hotspot and OPC UA lifecycles after joining its network."""

import argparse
import json
import re
import socket
import time
from pathlib import Path

import serial


class Console:
    def __init__(self, port):
        self.device = serial.Serial(port, 115200, timeout=0.1)
        time.sleep(0.3)
        self.device.reset_input_buffer()
        self.records = []

    def command(self, text, marker=b"> ", timeout=5):
        self.device.write(text.encode() + b"\r")
        response = b""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            response += self.device.read(4096)
            if marker in response:
                return response.decode(errors="replace")
        raise TimeoutError(f"Console did not complete {text.split()[0]}")

    def wait_status(self, predicate, timeout=45):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            time.sleep(0.3)
            status = self.command("status")
            if predicate(status):
                self.records.append(status)
                return status
        raise TimeoutError("Required state not reached: " + status)

    def stop(self):
        self.command("stop")
        return self.wait_status(lambda s: "server=0" in s and "ua_used=0 " in s)

    def start(self):
        self.command("start")
        return self.wait_status(lambda s: "server=1" in s)

    def reconnect(self):
        self.command("reconnect")
        return self.wait_status(lambda s: "network=3 " in s and "server=1" in s)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--output", type=Path, default=Path("build/opcua-hardware-checks.json"))
    args = parser.parse_args()
    console = Console(args.serial)
    results = {}
    try:
        status = console.wait_status(lambda s: "network=3 " in s and "server=1" in s)
        address = re.search(r"address=([\d.]+)", status)[1]
        for _ in range(10):
            console.stop()
            console.start()
        results["stop_free_restart_cycles"] = 10
        console.command("echo")
        console.wait_status(lambda s: "server=0" in s and "ua_used=0 " in s)
        with socket.create_connection((address, 5000), timeout=5) as connection:
            payload = bytes(range(256)) * 16
            connection.sendall(payload)
            response = bytearray()
            while len(response) < len(payload):
                chunk = connection.recv(len(payload) - len(response))
                assert chunk
                response.extend(chunk)
            assert response == payload
        console.start()
        results["echo_to_opcua_switch"] = "passed"
        console.command("disconnect")
        console.wait_status(lambda s: "network=1 " in s and "server=0" in s)
        console.reconnect()
        results["hotspot_restart"] = "passed"
        results["status_snapshots"] = console.records
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(results, indent=2) + "\n")
        print("PASS: server stop/start, echo switch and hotspot restart")
    finally:
        console.device.close()


if __name__ == "__main__":
    main()
