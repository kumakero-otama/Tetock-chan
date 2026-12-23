#!/usr/bin/env python3
"""Synthesize a short Teto utterance on macOS and play it over USB or Wi-Fi."""

import argparse
from pathlib import Path
import json
import socket
import struct
import subprocess
import tempfile
import time
import wave

VOICEPEAK = "/Applications/voicepeak.app/Contents/MacOS/voicepeak"
SAMPLE_RATE = 16000
MAX_BYTES = SAMPLE_RATE * 2 * 10
CHUNK_SIZE = 128
CONFIG = Path.home() / ".local/share/tetock-chan/wifi.json"
WIFI_PORT = 8765


def wait_for(port, expected, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline().decode("utf-8", errors="replace").strip()
        if line == expected:
            return
        if line.startswith(("VOICE ERROR", "VOICE BUSY", "ACTION ERROR")):
            raise RuntimeError(line)
    raise TimeoutError(f"Timed out waiting for {expected}")


def synthesize(text, directory):
    source = directory / "voice.wav"
    converted = directory / "voice-16k.wav"
    subprocess.run([VOICEPEAK, "-n", "Kasane Teto", "-s", text, "-o", str(source)], check=True)
    subprocess.run(["afconvert", "-f", "WAVE", "-d", "LEI16@16000", "-c", "1",
                    str(source), str(converted)], check=True)
    with wave.open(str(converted), "rb") as audio:
        if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate()) != (1, 2, SAMPLE_RATE):
            raise ValueError("Unexpected audio format")
        pcm = audio.readframes(audio.getnframes())
    if not pcm or len(pcm) > MAX_BYTES:
        raise ValueError("Please use a shorter sentence (maximum 10 seconds).")
    return pcm


def send_usb(pcm, port_name):
    import serial

    with serial.Serial(port_name, 115200, timeout=0.2, write_timeout=10) as port:
        time.sleep(0.5)
        port.reset_input_buffer()
        port.write(b"V")
        wait_for(port, "VOICE LENGTH", 5)
        port.write(struct.pack("<I", len(pcm)))
        wait_for(port, "VOICE READY", 5)
        for offset in range(0, len(pcm), CHUNK_SIZE):
            if offset:
                wait_for(port, "VOICE NEXT", 5)
            port.write(pcm[offset:offset + CHUNK_SIZE])
        wait_for(port, "VOICE PLAYING", 15)
        wait_for(port, "VOICE COMPLETE", 15)


def send_wifi(pcm, host, token):
    with socket.create_connection((host, WIFI_PORT), timeout=10) as connection:
        connection.settimeout(20)
        with connection.makefile("rb") as reply:
            connection.sendall(token.encode("ascii") + b"V")
            wait_for(reply, "VOICE LENGTH", 5)
            connection.sendall(struct.pack("<I", len(pcm)))
            wait_for(reply, "VOICE READY", 5)
            connection.sendall(pcm)
            wait_for(reply, "VOICE PLAYING", 15)
            wait_for(reply, "VOICE COMPLETE", 15)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("text")
    transport = parser.add_mutually_exclusive_group()
    transport.add_argument("--port", help="Use a USB serial port")
    transport.add_argument("--host", help="Override the Wi-Fi device hostname or IP")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        pcm = synthesize(args.text, Path(directory))
        if args.port:
            send_usb(pcm, args.port)
        elif CONFIG.exists() or args.host:
            if not CONFIG.exists():
                parser.error("Configure Wi-Fi first with configure_wifi.py.")
            config = json.loads(CONFIG.read_text())
            send_wifi(pcm, args.host or config["host"], config["token"])
        else:
            send_usb(pcm, "/dev/cu.usbmodem3101")
    print("Playback completed.")


if __name__ == "__main__":
    main()
