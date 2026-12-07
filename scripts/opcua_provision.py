#!/usr/bin/env python3
"""Change the controller hotspot name and passphrase over USB."""

import argparse
import getpass
import json
import re
import time
from pathlib import Path

import serial
from serial.tools import list_ports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port")
    parser.add_argument("--report", type=Path, default=Path("build/opcua-application-network.json"))
    args = parser.parse_args()
    candidates = [p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x0483, 0x5740)]
    if not args.port and len(candidates) != 1:
        parser.error("Specify --port; exactly one GIGA USB console was not found")
    ssid = input("Controller hotspot name: ")
    password = getpass.getpass("WPA2 password (saved on GIGA only): ")
    if not 1 <= len(ssid.encode()) <= 32 or not 8 <= len(password.encode()) <= 63:
        parser.error("SSID must be 1–32 bytes; password 8–63 bytes")
    if any(ord(c) < 32 or ord(c) == 127 for c in ssid) or not (password.isascii() and password.isprintable()):
        parser.error("The SSID must contain no control characters and the password must use printable ASCII")
    with serial.Serial(args.port or candidates[0], 115200, timeout=0.2) as console:
        time.sleep(0.4)
        console.reset_input_buffer()

        def wait_for(marker, timeout=10):
            response = b""
            deadline = time.monotonic() + timeout
            while marker not in response:
                if time.monotonic() >= deadline:
                    # Never include console bytes in credential-phase errors.
                    raise TimeoutError("Console prompt missing; retry after checking network status")
                response = (response + console.read(4096))[-16384:]
            return response

        console.write(b"network setup\r")
        wait_for(b"SSID: ")
        console.write(ssid.encode() + b"\r")
        wait_for(b"WPA2 password (hidden): ")
        console.write(password.encode() + b"\r")
        password = ""
        wait_for(b"Hotspot settings queued.")
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            time.sleep(0.5)
            console.write(b"network status\r")
            response = (wait_for(b"network memory=") + console.read(4096)).replace(b"\r", b"")
            if b"busy=1" in response:
                continue
            if b"result=0 " not in response:
                error = re.search(rb"result=(-?\d+)", response)
                raise RuntimeError(f"Hotspot update failed: {error[1].decode() if error else 'unknown'}")
            if b"saved=1 ssid=" + ssid.encode() + b"\n" not in response:
                raise RuntimeError("The controller did not save the requested hotspot name")
            if b"enabled=0 " in response:
                console.write(b"network enable\r")
                wait_for(b"Network request queued.")
                continue
            match = re.search(rb"address=(\d+\.\d+\.\d+\.\d+)", response)
            if match:
                address = match[1].decode()
                args.report.parent.mkdir(parents=True, exist_ok=True)
                args.report.write_text(
                    json.dumps({"address": address, "endpoint": f"opc.tcp://{address}:4840"}, indent=2) + "\n"
                )
                print(f"Join {ssid} using automatic IPv4 (DHCP), then open opc.tcp://{address}:4840.")
                return
        raise TimeoutError("Hotspot update did not complete within 90 seconds")


if __name__ == "__main__":
    main()
