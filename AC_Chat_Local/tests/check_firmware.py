"""Verify flash placement against the compiled ESP32 partition table."""
from pathlib import Path
import argparse
import re
import struct
import sys


def check(directory, flash_mb=16, min_nvs_kb=20, reference=None):
    directory = Path(directory)
    tables = list(directory.glob("*.ino.partitions.bin"))
    if len(tables) != 1:
        raise ValueError("Expected one compiled partition table.")
    table = tables[0].read_bytes()
    partitions = []
    for pos in range(0, len(table), 32):
        magic, kind, subtype, offset, size, name, flags = struct.unpack("<HBBLL16sL", table[pos:pos+32])
        if magic != 0x50AA:
            continue
        partitions.append({"name": name.split(b"\0", 1)[0].decode(), "type": kind,
                           "subtype": subtype, "offset": offset, "size": size})
    factory = min((p for p in partitions if p["type"] == 0), key=lambda p:p["offset"])
    nvs = next(p for p in partitions if p["type"] == 1 and p["subtype"] == 2)
    args = (directory / "flash_args").read_text()
    match = re.search(r"^(0x[0-9a-fA-F]+)\s+(\S+\.ino\.bin)\s*$", args, re.M)
    if not match or int(match[1], 16) != factory["offset"]:
        raise ValueError("Upload offset differs from app partition offset; do not flash.")
    if (directory / match[2]).stat().st_size > factory["size"]:
        raise ValueError("App image does not fit the partition.")
    if nvs["size"] < min_nvs_kb * 1024:
        raise ValueError("NVS is smaller than the requested minimum.")
    ordered = sorted(partitions, key=lambda p: p["offset"])
    for previous, following in zip(ordered, ordered[1:]):
        if previous["offset"] + previous["size"] > following["offset"]:
            raise ValueError("Partitions overlap.")
    if max(p["offset"] + p["size"] for p in partitions) > flash_mb * 1024 * 1024:
        raise ValueError("Partition layout exceeds the configured flash size.")
    if reference and (directory / "partitions.csv").read_bytes() != Path(reference).read_bytes():
        raise ValueError("Partition CSV differs from the working firmware backup.")
    print(f"PASS: upload/app offset={factory['offset']:#x}; "
          f"NVS={nvs['offset']:#x}, {nvs['size']//1024} KB; no overlap; fits {flash_mb} MB flash.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--flash-mb", type=int, default=16)
    parser.add_argument("--min-nvs-kb", type=int, default=20)
    parser.add_argument("--reference-partitions", type=Path)
    options = parser.parse_args()
    check(options.directory, options.flash_mb, options.min_nvs_kb, options.reference_partitions)
