#!/usr/bin/env python3
"""Listen on the Mac microphone for テトさん and subsequent robot commands."""

import argparse
import json
from pathlib import Path
from queue import Empty, Full, Queue
import re
import socket
import time
import unicodedata

import serial
from serial.tools import list_ports
import sounddevice
from vosk import KaldiRecognizer, Model, SetLogLevel

from speak import CONFIG, WIFI_PORT, wait_for

DEFAULT_MODEL = Path.home() / ".local/share/tetock-chan/models/vosk-model-small-ja-0.22"
WAKE_WORD = "てとさん"
COMMAND_WINDOW_SECONDS = 10
WAKE_PHRASE = "テト さん"
# Include common confusable phrases so the decoder can reject them.
ACTIONS = {
    "ライト を つけ て": (b"R", "ライトをつける"),
    "ドリル を 光ら せ て": (b"R", "ドリルを光らせる"),
    "ライト を 消し て": (b"D", "ライトを消す"),
    "ライト 消し て": (b"D", "ライトを消す"),
    "ドリル を 消し て": (b"D", "ドリルを消す"),
    "曲 かけ て": (b"P", "曲を再生"),
    "曲 を かけ て": (b"P", "曲を再生"),
    "曲 止め て": (b"S", "曲を停止"),
    "曲 を 止め て": (b"S", "曲を停止"),
    "止め て": (b"S", "曲を停止"),
}
REJECT_PHRASES = [
    "瀬戸 さん", "手 と 足", "ちょっと 待っ て", "待っ て",
    "やめ て", "曲 変え て", "曲 を 変え て", "ドリル を 止め て",
    "曲 つけ て",
]
WAKE_GRAMMAR = (
    [WAKE_PHRASE, "[unk]"] + list(ACTIONS) + REJECT_PHRASES
    + [f"{WAKE_PHRASE} {phrase}" for phrase in list(ACTIONS) + REJECT_PHRASES]
)


def normalize(text):
    text = unicodedata.normalize("NFKC", text)
    text = re.sub(r"^\s*(?:\[unk\]\s*)+", "", text)
    text = "".join(chr(ord(char) - 0x60) if "ァ" <= char <= "ヶ" else char for char in text)
    return re.sub(r"[\W_]+", "", text)


COMMANDS = {normalize(phrase): action for phrase, action in ACTIONS.items()}


class CommandSession:
    """Recognize a wake word, then accept one command during a short window."""

    def __init__(self):
        self.deadline = 0
        self.wake_in_utterance = False

    def process(self, text, final=False, now=None):
        if now is None:
            now = time.monotonic()
        normalized = normalize(text)
        operations = []
        if normalized.startswith(WAKE_WORD) and not self.wake_in_utterance:
            self.wake_in_utterance = True
            self.deadline = now + COMMAND_WINDOW_SECONDS
            operations.append((b"A", "テトさん：聞き取り開始"))

        if final:
            if now < self.deadline:
                command = normalized
                if command.startswith(WAKE_WORD):
                    command = command[len(WAKE_WORD):]
                action = COMMANDS.get(command)
                if action is not None:
                    operations.append(action)
                    self.deadline = 0
            self.wake_in_utterance = False
        return operations


def expected_reply(operation):
    return "WAKE OK" if operation == b"A" else "ACTION OK"


def notify_robot(host, token, operation=b"A"):
    with socket.create_connection((host, WIFI_PORT), timeout=3) as connection:
        connection.settimeout(3)
        connection.sendall(token.encode("ascii") + operation)
        with connection.makefile("rb") as response:
            message = response.readline().decode("utf-8", errors="replace").strip()
        if message != expected_reply(operation):
            raise RuntimeError(message or "No acknowledgement from Tetock-chan")


def notify_usb(port_name, operation=b"A"):
    # The original serial status messages also work with older firmware.
    expected = {
        b"A": "WAKE OK",
        b"E": "ACTION OK",
        b"N": "ACTION OK",
        b"F": "ACTION OK",
        b"R": "Red fill started",
        b"D": "Lights off",
        b"P": "Song playing from start",
        b"S": "Song stopped",
    }[operation]
    with serial.Serial(port_name, 115200, timeout=0.2, write_timeout=3) as port:
        time.sleep(0.15)
        port.reset_input_buffer()
        port.write(operation)
        wait_for(port, expected, 3)


def find_usb_port():
    candidates = [port.device for port in list_ports.comports() if "usbmodem" in port.device]
    return candidates[0] if len(candidates) == 1 else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", help="Microphone index or part of its name")
    parser.add_argument("--model", type=Path, default=DEFAULT_MODEL)
    transport = parser.add_mutually_exclusive_group()
    transport.add_argument("--host", help="Override the Wi-Fi device hostname or IP")
    transport.add_argument("--port", help="Use a specific USB serial port")
    transport.add_argument("--usb", action="store_true", help="Use automatic USB detection, even while disconnected")
    args = parser.parse_args()

    use_usb = bool(args.port or args.usb or (
        not args.host and (find_usb_port() or not CONFIG.exists())))
    if not use_usb:
        if not CONFIG.exists():
            parser.error("Connect the robot via USB or configure Wi-Fi first.")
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
    microphone = sounddevice.query_devices(device, "input")
    sample_rate = int(microphone["default_samplerate"])
    recognizer = KaldiRecognizer(model, sample_rate, json.dumps(WAKE_GRAMMAR, ensure_ascii=False))
    recognizer.SetPartialWords(True)
    detector = CommandSession()
    samples = Queue(maxsize=30)

    def on_audio(indata, frames, time_info, status):
        try:
            samples.put_nowait(bytes(indata))
        except Full:
            pass

    print(f"Microphone: {microphone['name']}", flush=True)
    print(f"Connection: {args.port or 'USB auto-detection' if use_usb else host}", flush=True)
    print("テトさんを待っています。Ctrl-Cで終了。", flush=True)
    try:
        with sounddevice.RawInputStream(
                device=device, samplerate=sample_rate, blocksize=sample_rate // 10,
                channels=1, dtype="int16", callback=on_audio):
            while True:
                try:
                    audio = samples.get(timeout=0.2)
                except Empty:
                    continue
                final = recognizer.AcceptWaveform(audio)
                result = json.loads(recognizer.Result() if final else recognizer.PartialResult())
                text = result.get("text" if final else "partial", "")
                for operation, description in detector.process(text, final):
                    try:
                        if use_usb:
                            port_name = args.port or find_usb_port()
                            if not port_name:
                                raise RuntimeError("USB connection not found")
                            notify_usb(port_name, operation)
                        else:
                            notify_robot(host, token, operation)
                        print(f"{description}：OK", flush=True)
                    except (OSError, RuntimeError) as error:
                        print(f"{description}：送信失敗 {error}", flush=True)
    except KeyboardInterrupt:
        print("\nStopped.")


if __name__ == "__main__":
    main()
