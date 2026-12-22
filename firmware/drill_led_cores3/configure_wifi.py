#!/usr/bin/env python3
"""Configure the CoreS3 over USB once, without recording Wi-Fi credentials on the Mac."""

import argparse
import getpass
import json
import os
from pathlib import Path
import secrets
import subprocess
import time

import serial

from speak import CONFIG


def prompt(label, hidden=False, gui=False):
    if not gui:
        return getpass.getpass(label + ": ") if hidden else input(label + ": ")
    script = 'text returned of (display dialog "' + label + '" default answer ""' + (
        " with hidden answer" if hidden else "") + ')'
    try:
        return subprocess.check_output(["osascript", "-e", script], text=True,
                                       stderr=subprocess.DEVNULL).rstrip("\n")
    except subprocess.CalledProcessError:
        raise SystemExit("Wi-Fi setup cancelled.") from None


def wait_for_reply(port, expected, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline().decode(errors="replace").strip()
        if line.startswith(expected):
            return line
        if line.startswith(("WIFI ERROR", "WIFI BUSY")):
            raise RuntimeError(line)
    raise TimeoutError(f"Timed out waiting for {expected}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="/dev/cu.usbmodem3101")
    parser.add_argument("--gui", action="store_true", help="Prompt in macOS dialogs")
    args = parser.parse_args()
    ssid = prompt("接続するWi-Fiのネットワーク名（SSID）", gui=args.gui).encode()
    password = prompt("Wi-Fiのパスワード", hidden=True, gui=args.gui).encode()
    if not 1 <= len(ssid) <= 32 or len(password) > 63:
        raise ValueError("Invalid Wi-Fi credentials length")
    token = secrets.token_hex(16)

    CONFIG.parent.mkdir(parents=True, exist_ok=True)
    with serial.Serial(args.port, 115200, timeout=0.2, write_timeout=5) as port:
        time.sleep(0.5)
        port.reset_input_buffer()
        port.write(b"W")
        wait_for_reply(port, "WIFI LENGTH")
        port.write(bytes((len(ssid), len(password))))
        wait_for_reply(port, "WIFI READY")
        port.write(ssid + password + token.encode("ascii"))
        wait_for_reply(port, "WIFI SAVED")

        # Save only the robot access token, with user-only permissions.
        temp = CONFIG.with_suffix(".tmp")
        descriptor = os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        try:
            with os.fdopen(descriptor, "w") as file:
                json.dump({"host": "tetock-chan.local", "token": token}, file)
            os.replace(temp, CONFIG)
        finally:
            if temp.exists():
                temp.unlink()

        print("Waiting for Wi-Fi connection...")
        line = wait_for_reply(port, "WIFI CONNECTED ", timeout=45)
        print("Connected:", line.split()[-1])


if __name__ == "__main__":
    main()
