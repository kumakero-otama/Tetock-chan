#!/usr/bin/env python3
"""Synthesize a short Teto utterance on macOS and play it over USB or Wi-Fi."""

import argparse
import audioop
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
STREAM_BLOCK_BYTES = 8192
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


def wav_data_header(path):
    """Read the format and data offset, even while the RIFF sizes are unfinished."""
    with path.open("rb") as source:
        header = source.read(12)
        if len(header) < 12:
            return None
        if header[:4] != b"RIFF" or header[8:12] != b"WAVE":
            raise ValueError("Unexpected VOICEPEAK output format")
        sample_rate = None
        while True:
            chunk = source.read(8)
            if len(chunk) < 8:
                return None
            kind, size = struct.unpack("<4sI", chunk)
            if kind == b"fmt ":
                data = source.read(size)
                if len(data) < size:
                    return None
                encoding, channels, sample_rate, _, _, bits = struct.unpack_from("<HHIIHH", data)
                if (encoding, channels, bits) != (1, 1, 16):
                    raise ValueError("Streaming requires mono 16-bit PCM from VOICEPEAK")
                if size % 2:
                    source.seek(1, 1)
            elif kind == b"data":
                if sample_rate is None:
                    raise ValueError("WAV data precedes its format")
                return source.tell(), sample_rate, size
            else:
                source.seek(size + size % 2, 1)


def stream_synthesis(text, directory):
    """Yield PCM blocks while VOICEPEAK is still writing the WAV data."""
    path = directory / "voice.wav"
    process = subprocess.Popen(
        [VOICEPEAK, "-n", "Kasane Teto", "-s", text, "-o", str(path)],
        stdout=subprocess.DEVNULL,
    )
    try:
        started = time.monotonic()
        header = None
        while header is None:
            if path.exists():
                header = wav_data_header(path)
            if header is None:
                if process.poll() is not None:
                    raise RuntimeError("VOICEPEAK did not produce a WAV header")
                if time.monotonic() - started > 20:
                    raise TimeoutError("Timed out waiting for VOICEPEAK")
                time.sleep(0.01)
        offset, source_rate, _ = header
        state = None
        pending = bytearray()
        position = offset
        first = True
        last_progress = time.monotonic()
        with path.open("rb", buffering=0) as source:
            while True:
                done = process.poll() is not None
                if done and process.returncode:
                    raise RuntimeError(f"VOICEPEAK exited with {process.returncode}")
                end = offset + wav_data_header(path)[2] if done else path.stat().st_size
                available = max(0, end - position)
                count = min(available - available % 2, 49152)
                if count:
                    source.seek(position)
                    data = source.read(count)
                    if len(data) % 2:
                        data = data[:-1]
                    if not data:
                        raise RuntimeError("Incomplete WAV data")
                    position += len(data)
                    last_progress = time.monotonic()
                    converted, state = audioop.ratecv(data, 2, 1, source_rate,
                                                      SAMPLE_RATE, state)
                    pending.extend(converted)
                    while len(pending) >= STREAM_BLOCK_BYTES:
                        if first:
                            print(f"First audio available: {time.monotonic() - started:.2f}s",
                                  flush=True)
                            first = False
                        yield bytes(pending[:STREAM_BLOCK_BYTES])
                        del pending[:STREAM_BLOCK_BYTES]
                elif done:
                    break
                else:
                    if time.monotonic() - last_progress > 5:
                        raise TimeoutError("VOICEPEAK stopped producing audio")
                    time.sleep(0.01)
        if pending:
            if first:
                print(f"First audio available: {time.monotonic() - started:.2f}s", flush=True)
            yield bytes(pending)
        elif first:
            raise RuntimeError("VOICEPEAK generated no audio")
    finally:
        if process.poll() is None:
            process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def send_stream(blocks, write, reply, usb):
    wait_for(reply, "STREAM READY", 5)
    first_queued = None
    byte_count = 0
    started = time.monotonic()
    for block in blocks:
        write(struct.pack("<I", len(block)))
        wait_for(reply, "STREAM BLOCK", 5)
        if usb:
            for offset in range(0, len(block), CHUNK_SIZE):
                if offset:
                    wait_for(reply, "STREAM NEXT", 5)
                write(block[offset:offset + CHUNK_SIZE])
        else:
            write(block)
        wait_for(reply, "STREAM QUEUED", 5)
        byte_count += len(block)
        if first_queued is None:
            first_queued = time.monotonic()
            print(f"First block queued for playback: {first_queued - started:.2f}s",
                  flush=True)
    write(struct.pack("<I", 0))
    wait_for(reply, "STREAM COMPLETE", 20)
    if first_queued is not None:
        print(f"Audio duration: {byte_count / (SAMPLE_RATE * 2):.2f}s; "
              f"playback elapsed: {time.monotonic() - first_queued:.2f}s", flush=True)


def stream_usb(blocks, port_name):
    import serial

    with serial.Serial(port_name, 115200, timeout=0.2, write_timeout=10) as port:
        time.sleep(0.15)
        port.reset_input_buffer()
        port.write(b"T")
        send_stream(blocks, port.write, port, True)


def stream_wifi(blocks, host, token):
    with socket.create_connection((host, WIFI_PORT), timeout=10) as connection:
        connection.settimeout(20)
        with connection.makefile("rb") as reply:
            connection.sendall(token.encode("ascii") + b"T")
            send_stream(blocks, connection.sendall, reply, False)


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
    parser.add_argument("--buffered", action="store_true", help="Use the old full-file transfer")
    transport = parser.add_mutually_exclusive_group()
    transport.add_argument("--port", help="Use a USB serial port")
    transport.add_argument("--host", help="Override the Wi-Fi device hostname or IP")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        audio = (synthesize(args.text, Path(directory)) if args.buffered
                 else stream_synthesis(args.text, Path(directory)))
        try:
            if args.port or not (CONFIG.exists() or args.host):
                sender = send_usb if args.buffered else stream_usb
                sender(audio, args.port or "/dev/cu.usbmodem3101")
            else:
                if not CONFIG.exists():
                    parser.error("Configure Wi-Fi first with configure_wifi.py.")
                config = json.loads(CONFIG.read_text())
                sender = send_wifi if args.buffered else stream_wifi
                sender(audio, args.host or config["host"], config["token"])
        finally:
            if not args.buffered:
                audio.close()
    print("Playback completed.")


if __name__ == "__main__":
    main()
