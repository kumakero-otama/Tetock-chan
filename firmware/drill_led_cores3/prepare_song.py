"""Convert a local MP3 to the PCM WAV image expected by the CoreS3 firmware."""

import argparse
from pathlib import Path
import subprocess
import tempfile
import wave

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("source", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()

with tempfile.TemporaryDirectory() as temp:
    converted = Path(temp) / "converted.wav"
    subprocess.run(
        ["afconvert", "-f", "WAVE", "-d", "LEI16@24000", "-c", "1",
         str(args.source.resolve()), str(converted)],
        check=True,
    )
    with wave.open(str(converted), "rb") as source:
        if source.getnchannels() != 1 or source.getsampwidth() != 2 or source.getframerate() != 24000:
            parser.error("Expected 24 kHz mono 16-bit PCM")
        if 44 + 2 * source.getnframes() > 0x9E0000:
            parser.error("The converted song is larger than the CoreS3 song partition")
        with wave.open(str(args.output), "wb") as output:
            output.setparams(source.getparams())
            output.writeframes(source.readframes(source.getnframes()))
