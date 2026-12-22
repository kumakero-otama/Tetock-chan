#!/usr/bin/env python3
"""Listen on the Mac microphone for テトさん and notify Tetock-chan."""

import argparse
from contextlib import ExitStack
import json
from pathlib import Path
from queue import Full, Queue
import re
import socket
import time
import unicodedata

import serial
import sounddevice
from vosk import KaldiRecognizer, Model, SetLogLevel

from speak import CONFIG, WIFI_PORT, wait_for

DEFAULT_MODEL = Path.home() / ".local/share/tetock-chan/models/vosk-model-small-ja-0.22"
WAKE_WORD = "てとさん"
COOLDOWN_SECONDS = 3
# Include similar-sounding alternatives and unknown speech so the decoder can reject them.
WAKE_GRAMMAR = ["テト さん", "瀬戸 さん", "手 と 足", "[unk]"]


def normalize(text):
    text = unicodedata.normalize("NFKC", text).lower()
    # Vosk's Japanese transcripts can include katakana and spaces between words.
    text = "".join(chr(ord(char) - 0x60) if "ァ" <= char <= "ヶ" else char for char in text)
    return re.sub(r"[\W_]+", "", text)


class WakeDetector:
    """Trigger once per utterance, with a cooldown between subsequent utterances."""

    def __init__(self):
        self.last_wake = float("-inf")
        self.triggered = False

    def process(self, text, final=False):
        now = time.monotonic()
        detected = not self.triggered and WAKE_WORD in normalize(text)
        if detected:
            self.triggered = True
            detected = now - self.last_wake >= COOLDOWN_SECONDS
            if detected:
                self.last_wake = now
        if final:
            self.triggered = False
        return detected


def notify_robot(host, token):
    with socket.create_connection((host, WIFI_PORT), timeout=3) as connection:
        connection.settimeout(3)
        connection.sendall(token.encode("ascii") + b"A")
        with connection.makefile("rb") as response:
            message = response.readline().decode("utf-8", errors="replace").strip()
        if message != "WAKE OK":
            raise RuntimeError(message or "No wake acknowledgement from Tetock-chan")


def notify_usb(port):
    port.write(b"A")
    wait_for(port, "WAKE OK", 3)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", help="Microphone index or part of its name")
    parser.add_argument("--model", type=Path, default=DEFAULT_MODEL)
    transport = parser.add_mutually_exclusive_group()
    transport.add_argument("--host", help="Override the Wi-Fi device hostname or IP")
    transport.add_argument("--port", help="Use a USB serial port instead of Wi-Fi")
    args = parser.parse_args()

    if not args.port:
        config = json.loads(CONFIG.read_text())
        host = args.host or config["host"]
        token = config["token"]
        if len(token.encode("ascii")) != 32:
            raise ValueError("Invalid Tetock-chan access token")

    SetLogLevel(-1)
    model = Model(str(args.model))
    device = args.device
    if device is not None and device.isdecimal():
        device = int(device)
    sample_rate = int(sounddevice.query_devices(device, "input")["default_samplerate"])
    recognizer = KaldiRecognizer(model, sample_rate, json.dumps(WAKE_GRAMMAR, ensure_ascii=False))
    # Ask the decoder for stable partial words, rather than reacting to incomplete guesses.
    recognizer.SetPartialWords(True)
    detector = WakeDetector()
    samples = Queue(maxsize=30)

    def on_audio(indata, frames, time_info, status):
        try:
            samples.put_nowait(bytes(indata))
        except Full:
            pass

    print("Listening for テトさん. Press Ctrl-C to stop.", flush=True)
    try:
        with ExitStack() as stack:
            usb_port = None
            if args.port:
                usb_port = stack.enter_context(serial.Serial(args.port, 115200, timeout=0.2,
                                                             write_timeout=3))
                time.sleep(0.5)
                usb_port.reset_input_buffer()
            stack.enter_context(sounddevice.RawInputStream(
                device=device, samplerate=sample_rate, blocksize=sample_rate // 10,
                channels=1, dtype="int16", callback=on_audio))
            while True:
                final = recognizer.AcceptWaveform(samples.get())
                result = json.loads(recognizer.Result() if final else recognizer.PartialResult())
                text = result.get("text" if final else "partial", "")
                if detector.process(text, final):
                    try:
                        if usb_port is not None:
                            notify_usb(usb_port)
                        else:
                            notify_robot(host, token)
                        print("テトさん: wake acknowledged", flush=True)
                    except (OSError, RuntimeError) as error:
                        print(f"Could not wake Tetock-chan: {error}", flush=True)
    except KeyboardInterrupt:
        print("\nStopped.")


if __name__ == "__main__":
    main()
