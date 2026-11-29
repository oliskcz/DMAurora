#!/usr/bin/env python3
"""Reproducible real-HAL Cortex-M0+ build and size harness."""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
LIB = HERE.parent
OUT = HERE / "out"
SRC = HERE / "src"
ROOT = LIB.parent.parent
DOCS = Path(r"C:\Users\Oliver Zoller\Documents\Lyrion")
TOOL_ROOT = Path(r"C:\ST\STM32CubeIDE_1.18.0\STM32CubeIDE\plugins")
TOOLS = {
    "14": TOOL_ROOT / r"com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740\tools\bin",
    "13": TOOL_ROOT / r"com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.13.3.rel1.win32_1.0.0.202411081344\tools\bin",
}
PROJECTS = {
    "c0": DOCS / "Lyrion-Core" / "Lyrion-Core-C0",
    "g0": DOCS / "Lyrion-Core" / "Lyrion-Core-G0",
}
REFS = {
    "original": ROOT / "Original" / "WS2812B",
    "deepseek": ROOT / "DeepseekFlash41" / "WS2812B",
    "glm": ROOT / "GLM" / "WS2812B",
    "gpt": ROOT / "GPTLuna" / "WS2812B",
    "optimized": LIB,
}


def run(cmd: list[str]) -> None:
    subprocess.run([str(x) for x in cmd], check=True)


def tool(gcc: str, name: str) -> str:
    return str(TOOLS[gcc] / f"arm-none-eabi-{name}.exe")


def device_info(device: str) -> dict:
    p = PROJECTS[device]
    family = device.upper()
    return {
        "project": p,
        "define": "STM32C031xx" if device == "c0" else "STM32G071xx",
        "hal": p / "Drivers" / f"STM32{family}xx_HAL_Driver",
        "device_inc": p / "Drivers" / "CMSIS" / "Device" / "ST" / f"STM32{family}xx" / "Include",
        "cmsis": p / "Drivers" / "CMSIS" / "Include",
        "startup": p / "Core" / "Startup" / ("startup_stm32c031g6ux.s" if device == "c0" else "startup_stm32g071xx.s"),
        "system": p / "Core" / "Src" / f"system_stm32{device}xx.c",
        "hal_prefix": f"stm32{device}xx_hal",
    }


def common_flags(device: str, driver_dir: Path, gcc: str, defines: list[str], modern: bool,
                 arr: int, core_hz: int, channel: int, lto: bool, active_leds: int = 2) -> list[str]:
    d = device_info(device)
    flags = [
        "-mcpu=cortex-m0plus", "-mthumb", "-Os", "-std=c99",
        "-ffunction-sections", "-fdata-sections", "-fno-common",
        "-ffreestanding", "-fno-builtin", "-fno-tree-loop-distribute-patterns",
        "-fno-jump-tables", "-Wall", "-Wextra", "-Werror", "-fstack-usage",
        f"-D{d['define']}", "-DUSE_HAL_DRIVER", f"-DBENCH_MODERN_API={int(modern)}",
        f"-DBENCH_ARR={arr}", f"-DBENCH_CORE_HZ={core_hz}U", f"-DBENCH_CHANNEL={channel}",
        f"-DBENCH_ACTIVE_LEDS={active_leds}",
    ]
    if lto:
        flags.append("-flto")
    flags += [f"-D{x}" for x in defines]
    flags += [
        f"-I{driver_dir}", f"-I{d['project'] / 'Core' / 'Inc'}",
        f"-I{d['hal'] / 'Inc'}", f"-I{d['hal'] / 'Inc' / 'Legacy'}",
        f"-I{d['device_inc']}", f"-I{d['cmsis']}", f"-I{SRC}",
    ]
    return flags


def compile_obj(gcc: str, flags: list[str], source: Path, output: Path) -> None:
    run([tool(gcc, "gcc"), *flags, "-c", source, "-o", output])


def size_values(gcc: str, image: Path) -> dict:
    text = subprocess.check_output([tool(gcc, "size"), str(image)], text=True)
    line = text.strip().splitlines()[-1].split()
    return {"text": int(line[0]), "data": int(line[1]), "bss": int(line[2]),
            "flash": int(line[0]) + int(line[1]), "size_raw": text}


def stack_values(image: Path) -> dict:
    su = image.with_suffix(".su")
    result = {"init": None, "send": None, "max": 0, "raw": ""}
    if not su.exists():
        return result
    raw = su.read_text(errors="replace")
    result["raw"] = raw
    for line in raw.splitlines():
        fields = line.split("\t")
        if len(fields) < 2 or not fields[1].isdigit():
            continue
        amount = int(fields[1])
        result["max"] = max(result["max"], amount)
        name = fields[0].split(":")[-1]
        if name == "WS2812_Init":
            result["init"] = amount
        elif name == "WS2812_Send":
            result["send"] = amount
    return result


def build_spec(spec: dict, gcc: str = "14", full: bool = True) -> dict:
    OUT.mkdir(parents=True, exist_ok=True)
    tag = spec["tag"] + ("_gcc13" if gcc == "13" else "")
    driver_dir = Path(spec.get("driver_dir", REFS[spec.get("driver", "optimized")]))
    device = spec.get("device", "c0")
    modern = bool(spec.get("modern", spec.get("driver") in (None, "optimized")))
    defines = list(spec.get("defines", []))
    arr = int(spec.get("arr", 59))
    core_hz = int(spec.get("core_hz", 48000000))
    channel = int(spec.get("channel", 3))
    lto = bool(spec.get("lto", False))
    flags = common_flags(device, driver_dir, gcc, defines, modern, arr, core_hz, channel, lto,
                         int(spec.get("active_leds", 2)))
    driver_o = OUT / f"{tag}-driver.o"
    bench_o = OUT / f"{tag}-bench.o"
    stub_o = OUT / f"{tag}-stub.o"
    compile_obj(gcc, flags, driver_dir / "ws2812.c", driver_o)
    compile_obj(gcc, flags, SRC / "bench_main.c", bench_o)
    compile_obj(gcc, flags, SRC / "hal_stubs.c", stub_o)
    elf = OUT / f"{tag}.elf"
    mapfile = OUT / f"{tag}.map"
    run([tool(gcc, "gcc"), "-mcpu=cortex-m0plus", "-mthumb", "-nostdlib",
         *(["-flto"] if lto else []), f"-Wl,-T,{SRC / 'link.ld'}",
         f"-Wl,-Map,{mapfile}", "-Wl,--build-id=none",
         driver_o, bench_o, stub_o, "-o", elf])
    result = dict(spec)
    result.update({"tag": tag, "gcc": gcc, "driver_dir": str(driver_dir),
                   "defines": defines, "elf": str(elf), "driver_o": str(driver_o),
                   "driver_size": size_values(gcc, driver_o), "stack": stack_values(driver_o)})
    if full:
        d = device_info(device)
        hal_sources = [d["hal"] / "Src" / f"{d['hal_prefix']}{suffix}.c" for suffix in
                       ("", "_cortex", "_dma", "_gpio", "_tim", "_tim_ex")]
        objects = [driver_o]
        for index, source in enumerate(hal_sources + [d["system"], SRC / "fw_main.c"]):
            obj = OUT / f"{tag}-fw-{index}.o"
            compile_obj(gcc, flags, source, obj)
            objects.append(obj)
        fw = OUT / f"{tag}-fw.elf"
        run([tool(gcc, "gcc"), "-mcpu=cortex-m0plus", "-mthumb", *(["-flto"] if lto else []),
             d["startup"], *objects, "-o", fw, f"-T{SRC / 'fw_link.ld'}",
             "--specs=nano.specs", "--specs=nosys.specs", "-Wl,--gc-sections",
             f"-Wl,-Map={OUT / (tag + '-fw.map')}", "-Wl,--build-id=none"])
        result["fw"] = str(fw)
        result["fw_size"] = size_values(gcc, fw)
    return result


def specs_for(suite: str) -> list[dict]:
    refs = [{"tag": f"ref_{name}", "driver": name, "modern": False} for name in
            ("original", "deepseek", "glm", "gpt")]
    before = [
        {"tag": "before_safe", "driver": "optimized", "defines": []},
        {"tag": "before_compact", "driver": "optimized", "defines": ["WS2812_PROFILE_COMPACT"]},
        {"tag": "before_compact_byte", "driver": "optimized",
         "defines": ["WS2812_PROFILE_COMPACT", "WS2812_USE_BYTE_DMA=1"]},
    ]
    final = [
        {"tag": "new_safe", "driver": "optimized", "defines": []},
        {"tag": "new_compact", "driver": "optimized", "defines": ["WS2812_PROFILE_COMPACT"]},
        {"tag": "new_compact_byte", "driver": "optimized",
         "defines": ["WS2812_PROFILE_COMPACT", "WS2812_USE_BYTE_DMA=1"]},
        {"tag": "new_fastest", "driver": "optimized", "defines": ["WS2812_PROFILE_FASTEST"]},
        {"tag": "new_fastest_fixed2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_FASTEST", "WS2812_FIXED_LED_COUNT=2"]},
        {"tag": "new_smallest", "driver": "optimized", "defines": ["WS2812_PROFILE_SMALLEST"]},
        {"tag": "new_smallest_byte", "driver": "optimized",
         "defines": ["WS2812_PROFILE_SMALLEST", "WS2812_USE_BYTE_DMA=1"]},
        {"tag": "new_fastest_hal", "driver": "optimized",
         "defines": ["WS2812_PROFILE_FASTEST", "WS2812_USE_DIRECT_TIM_START=0"]},
        {"tag": "new_fastest_hal_fixed2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_FASTEST", "WS2812_USE_DIRECT_TIM_START=0", "WS2812_FIXED_LED_COUNT=2"]},
        {"tag": "new_balanced", "driver": "optimized",
         "defines": ["WS2812_PROFILE_BALANCED"]},
        {"tag": "new_runtime_balanced_max4", "driver": "optimized", "channel": 3,
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_ENABLE_RUNTIME_HANDLES=1", "WS2812_MAX_LEDS=4",
                     "BENCH_RUNTIME_HANDLES=1"]},
        {"tag": "new_runtime_tim1_one", "driver": "optimized", "active_leds": 1, "channel": 1,
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_ENABLE_RUNTIME_HANDLES=1", "WS2812_MAX_LEDS=4",
                     "WS2812_TIM_CHANNEL=TIM_CHANNEL_1", "BENCH_RUNTIME_HANDLES=1"]},
        {"tag": "new_balanced_direct_max4", "driver": "optimized",
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=4"]},
        {"tag": "new_balanced_direct_max2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=2"]},
        {"tag": "new_balanced_direct_max4_one", "driver": "optimized", "active_leds": 1,
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=4"]},
        {"tag": "new_g0_balanced", "driver": "optimized", "device": "g0", "core_hz": 64000000,
         "arr": 79, "channel": 4,
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_PWM_HIGH_0=24", "WS2812_PWM_HIGH_1=48",
                     "WS2812_TIM_CHANNEL=TIM_CHANNEL_4", "WS2812_DMA_HANDLE=hdma_tim3_up",
                     "WS2812_DMA_INSTANCE=DMA1_Channel7", "WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn",
                     "BENCH_DMA_UP=1"]},
        {"tag": "new_balanced_nibble", "driver": "optimized",
         "defines": ["WS2812_PROFILE_SMALLEST", "WS2812_ENCODER_NIBBLE_LUT=1", "WS2812_USE_DIRECT_TIM_START=0"]},
        {"tag": "new_safe_frame2", "driver": "optimized",
         "defines": ["WS2812_ENCODER_FRAME=2"]},
        {"tag": "new_safe_frame2_clear4", "driver": "optimized",
         "defines": ["WS2812_ENCODER_FRAME=2", "WS2812_INIT_CLEAR_UNROLL=4"]},
        {"tag": "new_safe_frame2_clear8", "driver": "optimized",
         "defines": ["WS2812_ENCODER_FRAME=2", "WS2812_INIT_CLEAR_UNROLL=8"]},
        {"tag": "new_balanced_frame2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_BALANCED", "WS2812_ENCODER_FRAME=2"]},
        {"tag": "new_balanced_frame", "driver": "optimized",
         "defines": ["WS2812_PROFILE_SMALLEST", "WS2812_ENCODER_UNROLL=1", "WS2812_ENCODER_FRAME=1", "WS2812_USE_DIRECT_TIM_START=0"]},
        {"tag": "new_balanced_clear2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_SMALLEST", "WS2812_ENCODER_UNROLL=1", "WS2812_USE_DIRECT_TIM_START=0", "WS2812_INIT_CLEAR_UNROLL=2"]},
        {"tag": "new_balanced_lean", "driver": "optimized",
         "defines": ["WS2812_PROFILE_SMALLEST", "WS2812_ENCODER_UNROLL=1", "WS2812_USE_DIRECT_TIM_START=0", "WS2812_INIT_CLEAR_UNROLL=2", "WS2812_ASSUME_INITIALIZED=1", "WS2812_ENABLE_DSB=0"]},
        {"tag": "new_fastest_hal_lean_fixed2", "driver": "optimized",
         "defines": ["WS2812_PROFILE_FASTEST", "WS2812_USE_DIRECT_TIM_START=0", "WS2812_FIXED_LED_COUNT=2", "WS2812_INIT_CLEAR_UNROLL=2", "WS2812_ASSUME_INITIALIZED=1", "WS2812_ENABLE_DSB=0"]},
        {"tag": "new_compact_hal", "driver": "optimized",
         "defines": ["WS2812_PROFILE_COMPACT", "WS2812_USE_DIRECT_TIM_START=0"]},
        {"tag": "new_fastest_lto", "driver": "optimized", "defines": ["WS2812_PROFILE_FASTEST"], "lto": True},
    ]
    return {"refs": refs, "before": refs + before, "final": refs + before + final,
            "new": final}.get(suite, [])


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", choices=("refs", "before", "new", "final"), default="before")
    ap.add_argument("--gcc", choices=("13", "14"), default="14")
    ap.add_argument("--no-full", action="store_true")
    ap.add_argument("--only", action="append", help="Build only this suite tag (repeatable)")
    ap.add_argument("--spec", help="JSON build specification; overrides --suite")
    args = ap.parse_args()
    specs = [json.loads(args.spec)] if args.spec else specs_for(args.suite)
    if args.only:
        specs = [item for item in specs if item["tag"] in args.only]
    if not specs:
        ap.error("no build specifications")
    results = []
    for spec in specs:
        print(f"BUILD {spec['tag']} GCC {args.gcc}", flush=True)
        result = build_spec(spec, args.gcc, not args.no_full)
        results.append(result)
        ds = result["driver_size"]
        print(f"  driver text={ds['text']} data={ds['data']} bss={ds['bss']} "
              f"stack Init={result['stack']['init']} Send={result['stack']['send']}", flush=True)
        if "fw_size" in result:
            fs = result["fw_size"]
            print(f"  firmware flash={fs['flash']} text={fs['text']} data={fs['data']} bss={fs['bss']}", flush=True)
    out = OUT / f"build_{args.suite}_gcc{args.gcc}.json"
    if args.spec:
        out = OUT / f"build_{results[0]['tag']}.json"
    previous = []
    if out.exists():
        try:
            previous = json.loads(out.read_text())
        except Exception:
            previous = []
    by_tag = {x["tag"]: x for x in previous if isinstance(x, dict) and "tag" in x}
    by_tag.update({x["tag"]: x for x in results})
    out.write_text(json.dumps(list(by_tag.values()), indent=2))
    print(f"WROTE {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
