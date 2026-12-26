"""Confronta le misure di LoudnessTests con ffmpeg. Tolleranza: 0,2.

Uso: compare_with_ffmpeg.py <eseguibile LoudnessTests>
"""
import csv
import math
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

TOLERANCE = 0.2


def ffmpeg(path, audio_filter):
    return subprocess.run(
        ["ffmpeg", "-hide_banner", "-nostats", "-i", str(path), "-af", audio_filter, "-f", "null", "-"],
        capture_output=True, text=True, check=True).stderr


def reference(path):
    log = ffmpeg(path, "ebur128=peak=true")
    summary = log[log.rindex("Summary:"):]
    frames = re.findall(r"M:\s*(\S+)\s+S:\s*(\S+)\s+I:", log)
    stats = ffmpeg(path, "astats")

    def find(pattern, text):
        return float(re.search(pattern, text).group(1))

    return {
        "momentary": float(frames[-1][0]),
        "shortTerm": float(frames[-1][1]),
        "integrated": find(r"I:\s+(\S+) LUFS", summary),
        "lra": find(r"LRA:\s+(\S+) LU", summary),
        "truePeak": find(r"Peak:\s+(\S+) dBFS", summary),
        "crest": 20 * math.log10(find(r"Crest factor: (\S+)", stats)),
        "dc": find(r"DC offset: (\S+)", stats),
    }


with tempfile.TemporaryDirectory() as folder:
    subprocess.run([sys.argv[1], folder], check=True)
    rows = list(csv.DictReader(open(Path(folder) / "results.csv")))
    with ThreadPoolExecutor() as pool:
        references = list(pool.map(lambda row: reference(Path(folder) / row["file"]), rows))

worst, failures = {}, 0
for row, expected in zip(rows, references):
    for name, value in expected.items():
        difference = abs(float(row[name]) - value)
        worst[name] = max(worst.get(name, 0), difference)
        # L'offset continuo è lineare: 0,2 non avrebbe senso.
        if not difference <= (0.001 if name == "dc" else TOLERANCE):
            failures += 1
            print(f"ERRORE: {row['file']} {name}: plugin {row[name]}, ffmpeg {value}")

print("Differenza massima:", ", ".join(f"{k} {v:.4f}" for k, v in worst.items()))
print(f"{len(rows)} file, {failures} errori")
sys.exit(1 if failures or not rows else 0)
