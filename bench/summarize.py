#!/usr/bin/env python3
"""Generate compact machine-readable and Markdown measurement summaries."""
from __future__ import annotations
import json
from pathlib import Path
from build import size_values

HERE = Path(__file__).resolve().parent
OUT = HERE / "out"
SELECTED = [
    "ref_original", "ref_deepseek", "ref_glm", "ref_gpt",
    "before_safe", "before_compact", "before_compact_byte",
    "new_safe", "new_compact", "new_compact_byte", "new_smallest", "new_smallest_byte",
    "new_balanced", "new_balanced_direct_max4", "new_balanced_direct_max4_one", "new_balanced_direct_max2", "new_balanced_frame2", "new_balanced_nibble",
    "new_fastest", "new_fastest_fixed2", "new_fastest_hal", "new_fastest_hal_fixed2",
    "new_fastest_hal_lean_fixed2", "new_compact_hal",
]


def main():
    before_build = {x["tag"]: x for x in json.loads((OUT / "build_before_gcc14.json").read_text())}
    new_build = {x["tag"]: x for x in json.loads((OUT / "build_new_gcc14.json").read_text())}
    before_measure = json.loads((OUT / "measure_before_gcc14.json").read_text())
    new_measure = json.loads((OUT / "measure_new_gcc14.json").read_text())
    build = {**before_build, **new_build}
    measure = {**before_measure, **new_measure}
    rows = []
    for tag in SELECTED:
        if tag not in build or tag not in measure:
            rows.append({"tag": tag, "status": "MISSING"})
            continue
        b = dict(build[tag])
        if "fw_size" not in b:
            # Early baseline ELFs are preserved even when a later no-full
            # object rebuild updates the JSON entry. Never rebuild them from
            # the optimized working source.
            preserved = OUT / f"{tag}-fw.elf"
            if preserved.exists():
                b["fw"] = str(preserved)
                b["fw_size"] = size_values("14", preserved)
        m = measure[tag]
        row = {
            "tag": tag,
            "driver_text": b["driver_size"]["text"], "driver_bss": b["driver_size"]["bss"],
            "firmware_flash": b.get("fw_size", {}).get("flash"),
            "firmware_bss": b.get("fw_size", {}).get("bss"),
            "init_stack": b["stack"]["init"], "send_stack": b["stack"]["send"],
            "max_stack": b["stack"]["max"],
            "animated": m["animated_100"]["driver_per_frame"],
            "static": m["static_100"]["driver_per_frame"],
            "total_animated": sum(v for name, v in m["animated_100"]["counts"].items() if name != "bench_main") / 100.0,
            "total_static": sum(v for name, v in m["static_100"]["counts"].items() if name != "bench_main") / 100.0,
            "single": m["single_frame"]["driver_per_frame"],
            "setled": m["setled_1000"]["driver_per_frame"],
            "setbrightness": m["setbrightness_1000"]["driver_per_frame"],
            "hue": m["hue_256"]["driver_per_frame"],
            "slots": m["animated_100"]["dma_len"], "frame_us": m["animated_100"]["frame_us"],
        }
        rows.append(row)
    (OUT / "summary.json").write_text(json.dumps(rows, indent=2))
    lines = ["| Profile | Driver text | Driver BSS | FW flash | FW BSS | Init/Send stack | Driver anim | Total anim | Driver static | Total static | Single |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for row in rows:
        if row.get("status") == "MISSING":
            lines.append(f"| {row['tag']} | MISSING | | | | | | | |")
            continue
        fw = "n/a" if row["firmware_flash"] is None else str(row["firmware_flash"])
        fwb = "n/a" if row["firmware_bss"] is None else str(row["firmware_bss"])
        lines.append(f"| {row['tag']} | {row['driver_text']} | {row['driver_bss']} | {fw} | {fwb} | "
                     f"{row['init_stack']}/{row['send_stack']} | {row['animated']:.2f} | {row['total_animated']:.2f} | "
                     f"{row['static']:.2f} | {row['total_static']:.2f} | {row['single']:.2f} |")
    (OUT / "summary.md").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    matrix_summary = {}
    for gcc in ("14", "13"):
        entries = json.loads((OUT / f"matrix_gcc{gcc}.json").read_text())
        matrix_summary[gcc] = {
            "entries": len(entries), "passed": sum(x["status"] == "PASS" for x in entries),
            "valid_stream_builds": sum(x.get("frames", 0) == 1006 for x in entries),
            "complete_streams": sum(x.get("frames", 0) for x in entries),
            "hue_checks": sum(x.get("hue_values", 0) for x in entries),
            "negative_compile_pass": sum(x.get("expected") == "compile rejection" and x["status"] == "PASS" for x in entries),
            "cpp_pass": sum("cpp_object" in x and x["status"] == "PASS" for x in entries),
            "failed_tags": [x["tag"] for x in entries if x["status"] != "PASS"],
        }
    (OUT / "matrix_summary.json").write_text(json.dumps(matrix_summary, indent=2))
    print(json.dumps(matrix_summary, indent=2))


if __name__ == "__main__":
    main()
