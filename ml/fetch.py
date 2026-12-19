"""Download the labelled project subset of ESC-50 into an ignored local cache."""
import csv
import hashlib
import re
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / ".tools" / "esc50"
REV = "33c8ce9eb2cf0b1c2f8bcf322eb349b6be34dbb6"
BASE = "https://raw.githubusercontent.com/karolpiczak/ESC-50/" + REV + "/"
NEGATIVES = ("dog", "rain", "sneezing", "laughing", "coughing", "clock_alarm",
             "washing_machine", "vacuum_cleaner", "door_wood_knock", "cat")


def fetch(name):
    path = CACHE / Path(name).name
    if not path.exists():
        for attempt in range(4):
            try:
                with urlopen(BASE + name, timeout=30) as response:
                    data = response.read(1024 * 1024)
                if name.endswith(".wav") and (data[:4] != b"RIFF" or
                        int.from_bytes(data[4:8], "little") + 8 != len(data)):
                    raise ValueError("Expected a complete WAV for " + name)
                path.write_bytes(data)
                break
            except (OSError, ValueError):
                if attempt == 3:
                    raise
                time.sleep(1 + attempt)
    return path


def select():
    with fetch("meta/esc50.csv").open(encoding="utf-8-sig") as fp:
        rows = list(csv.DictReader(fp))
    chosen = []
    for category in ("crying_baby", *NEGATIVES):
        for fold in range(1, 6):
            clips = [r for r in rows if r["category"] == category and int(r["fold"]) == fold]
            for r in clips[:8 if category == "crying_baby" else 3]:
                if not re.fullmatch(r"[0-9]+-[0-9]+-[A-Z]+-[0-9]+\.wav", r["filename"]):
                    raise ValueError(r["filename"])
                chosen.append(r)
    # Move one whole 5-clip source to test and one 2-clip source to validation.
    # This keeps 21 independent-from-training cry clips for evaluation.
    for r in chosen:
        r["split"] = ("test" if int(r["fold"]) > 3 or r["src_file"] == "152007" else
                      "val" if r["fold"] == "3" or r["src_file"] == "66637" else "train")
    for src in {r["src_file"] for r in chosen}:
        assert len({r["split"] for r in chosen if r["src_file"] == src}) == 1
    return chosen


def download(r):
    audio = fetch("audio/" + r["filename"])
    r["sha256"] = hashlib.sha256(audio.read_bytes()).hexdigest()


if __name__ == "__main__":
    CACHE.mkdir(parents=True, exist_ok=True)
    selected = select()
    print("Selected", len(selected), "clips", flush=True)
    with ThreadPoolExecutor(max_workers=5) as pool:
        for i, _ in enumerate(pool.map(download, selected), 1):
            if i % 25 == 0:
                print("Checked", i, flush=True)
    with (ROOT / "ml/manifest.csv").open("w", newline="", encoding="utf-8") as out:
        writer = csv.DictWriter(out, fieldnames=list(selected[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(selected)
    print("Wrote manifest.csv")
