#!/usr/bin/env python3
"""Relink preserved baseline driver objects with the current harness only."""
from pathlib import Path
from build import common_flags, compile_obj, run, tool, REFS, SRC, OUT


def main():
    import json
    specs = json.loads((OUT / "build_before_gcc14.json").read_text())
    for spec in specs:
        tag = spec["tag"]
        driver_dir = Path(spec.get("driver_dir", REFS[spec.get("driver", "optimized")]))
        flags = common_flags(spec.get("device", "c0"), driver_dir, "14", spec.get("defines", []),
                             bool(spec.get("modern", spec.get("driver") in (None, "optimized"))), int(spec.get("arr", 59)),
                             int(spec.get("core_hz", 48000000)), int(spec.get("channel", 3)), False)
        bench = OUT / f"{tag}-bench.o"
        stub = OUT / f"{tag}-stub.o"
        compile_obj("14", flags, SRC / "bench_main.c", bench)
        compile_obj("14", flags, SRC / "hal_stubs.c", stub)
        driver = OUT / f"{tag}-driver.o"
        if not driver.exists():
            raise RuntimeError(f"preserved baseline object missing: {driver}")
        run([tool("14", "gcc"), "-mcpu=cortex-m0plus", "-mthumb", "-nostdlib",
             f"-Wl,-T,{SRC / 'link.ld'}", f"-Wl,-Map={OUT / (tag + '.map')}",
             "-Wl,--build-id=none", driver, bench, stub, "-o", OUT / f"{tag}.elf"])
        print(f"RELINKED {tag}")


if __name__ == "__main__":
    main()
