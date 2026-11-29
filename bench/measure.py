#!/usr/bin/env python3
"""Dynamic instruction and protocol-time measurements for built ELFs."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import sys
from emulate import Runner

HERE = Path(__file__).resolve().parent
OUT = HERE / "out"
CASES = (("single_frame", 0, 1), ("animated_100", 1, 100),
         ("static_100", 2, 100), ("hue_256", 3, 256),
         ("setled_1000", 4, 1000), ("setbrightness_1000", 5, 1000))


def measure(elf):
    result = {}
    for name, case, frames in CASES:
        with Runner(elf, count_code=True) as runner:
            if not runner.run(case, frames):
                raise RuntimeError(f"Error_Handler in {elf}, case {case}")
            raw = runner.result()
        counts = raw["counts"]
        result[name] = {
            "frames": frames, "driver_total": raw["driver"],
            "driver_per_frame": raw["driver"] / frames,
            "all_instructions": raw["total"], "counts": counts,
            "dma_len": raw["dma_len"], "dma_starts": raw["dma_starts"],
            "delay_ms": raw["delay_ms"],
            "frame_us": raw["dma_len"] * 1.25 + (raw["delay_ms"] / frames) * 1000.0,
        }
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build_json", nargs="?", default=str(OUT / "build_before_gcc14.json"))
    ap.add_argument("--only", action="append")
    args = ap.parse_args()
    specs = json.loads(Path(args.build_json).read_text())
    output = {}
    for spec in specs:
        if args.only and spec["tag"] not in args.only:
            continue
        print(f"MEASURE {spec['tag']}", flush=True)
        output[spec["tag"]] = measure(spec["elf"])
        animated = output[spec["tag"]]["animated_100"]
        static = output[spec["tag"]]["static_100"]
        print(f"  animated={animated['driver_per_frame']:.3f} static={static['driver_per_frame']:.3f} "
              f"slots={animated['dma_len']} frame_us={animated['frame_us']:.2f}", flush=True)
    destination = Path(args.build_json).with_name(Path(args.build_json).stem.replace("build_", "measure_") + ".json")
    destination.write_text(json.dumps(output, indent=2))
    print(f"WROTE {destination}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
