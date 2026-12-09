"""Record the existing local API during a physical test; never opens the COM port."""
import argparse
from collections import Counter
from datetime import datetime
import json
from pathlib import Path
import re
import time
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("label")
    parser.add_argument("--seconds", type=float, default=180)
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z0-9_-]{1,60}", args.label):
        parser.error("label must contain only a-z, 0-9, underscores or hyphens")
    if not 1 <= args.seconds <= 600:
        parser.error("seconds must be between 1 and 600")
    data = ROOT / "data"
    data.mkdir(exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    target = data / f"{args.label}_{stamp}.jsonl"
    stop_file = target.with_suffix(".stop")
    print(f"recording={target}", flush=True)
    print(f"stop_file={stop_file}", flush=True)
    end = time.monotonic() + args.seconds
    last = None
    counts, qualities = Counter(), Counter()
    frames = 0
    with target.open("x", encoding="utf-8") as output:
        output.write(json.dumps({"capture_label": args.label, "started_at": time.time()}) + "\n")
        output.flush()
        while time.monotonic() < end and not stop_file.exists():
            try:
                with urlopen("http://127.0.0.1:8766/api/status", timeout=2) as response:
                    state = json.load(response)
                edge = state["edge"]
                frame = edge.get("frame")
                key = (frame["boot_id"], frame["seq"]) if frame else None
                if key is not None and key != last:
                    state["captured_at"] = time.time()
                    output.write(json.dumps(state, ensure_ascii=False, allow_nan=False) + "\n")
                    output.flush()
                    last = key
                    frames += 1
                    counts[str(edge["in_view_count"])] += 1
                    qualities[edge["quality"]] += 1
            except (OSError, ValueError) as exc:
                output.write(json.dumps({"capture_error": str(exc), "captured_at": time.time()}) + "\n")
                output.flush()
            time.sleep(0.08)
    print(json.dumps({"frames": frames, "counts": counts, "quality": qualities}), flush=True)


if __name__ == "__main__":
    main()
