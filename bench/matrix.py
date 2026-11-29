#!/usr/bin/env python3
"""Required compile/runtime matrix for GCC 14.3.1 and GCC 13.3.1."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import subprocess
import sys
from build import build_spec, common_flags, tool, SRC, OUT
from verify import verify_config, TIM1

C0_8 = ["WS2812_PWM_HIGH_0=3", "WS2812_PWM_HIGH_1=6"]
C0_48 = ["WS2812_PWM_HIGH_0=18", "WS2812_PWM_HIGH_1=36"]
G0_64 = ["WS2812_PWM_HIGH_0=24", "WS2812_PWM_HIGH_1=48", "WS2812_TIM_CHANNEL=TIM_CHANNEL_4",
         "WS2812_DMA_HANDLE=hdma_tim3_up"]


def spec(tag, defines, device="c0", core=8000000, arr=9, channel=3, **kw):
    value = {"tag": tag, "driver": "optimized", "modern": True, "defines": list(defines),
             "device": device, "core_hz": core, "arr": arr, "channel": channel}
    value.update(kw)
    return value


def matrix_specs():
    return [
        spec("c0_8_safe", C0_8),
        spec("c0_8_safe_byte", C0_8 + ["WS2812_USE_BYTE_DMA=1"]),
        spec("c0_8_ch1", C0_8 + ["WS2812_TIM_CHANNEL=TIM_CHANNEL_1"], channel=1),
        spec("c0_8_fixed3_legacy", C0_8 + ["WS2812_FIXED_LED_COUNT=3"]),
        spec("c0_8_fixed0_explicit", C0_8 + ["WS2812_FIXED_LED_COUNT=0"]),
        spec("c0_8_no_dirty", C0_8 + ["WS2812_ENABLE_DIRTY_SKIP=0"]),
        spec("c0_48_safe", C0_48, core=48000000, arr=59),
        spec("g0_64_ch1_safe", G0_64 + ["WS2812_DMA_INSTANCE=DMA1_Channel1", "WS2812_DMA_IRQ=DMA1_Channel1_IRQn"],
             device="g0", core=64000000, arr=79, channel=4),
        spec("g0_64_ch7_compact", G0_64 + ["WS2812_PROFILE_COMPACT", "WS2812_DMA_INSTANCE=DMA1_Channel7",
             "WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn"], device="g0", core=64000000, arr=79, channel=4),
        spec("c0_8_hue_off", C0_8 + ["WS2812_ENABLE_HUETORGB=0"]),
        spec("c0_8_compact", C0_8 + ["WS2812_PROFILE_COMPACT"]),
        spec("c0_8_compact_byte", C0_8 + ["WS2812_PROFILE_COMPACT", "WS2812_USE_BYTE_DMA=1"]),
        spec("c0_8_safe_direct", C0_8 + ["WS2812_USE_DIRECT_TIM_START=1"]),
        spec("c0_8_leading2", C0_8 + ["WS2812_LEADING_SLOTS=2"]),
        spec("c0_8_leading2_byte", C0_8 + ["WS2812_PROFILE_COMPACT", "WS2812_LEADING_SLOTS=2", "WS2812_USE_BYTE_DMA=1"]),
        spec("c0_8_reset44", C0_8 + ["WS2812_RESET_SLOTS=44"]),
        spec("c0_8_max1", C0_8 + ["WS2812_MAX_LEDS=1"]),
        spec("c0_8_max2", C0_8 + ["WS2812_MAX_LEDS=2"]),
        spec("c0_8_max3", C0_8 + ["WS2812_MAX_LEDS=3"]),
        spec("c0_8_fastest", C0_8 + ["WS2812_PROFILE_FASTEST"]),
        spec("c0_8_fastest_hal", C0_8 + ["WS2812_PROFILE_FASTEST", "WS2812_USE_DIRECT_TIM_START=0"]),
        spec("c0_8_fastest_byte", C0_8 + ["WS2812_PROFILE_FASTEST", "WS2812_USE_BYTE_DMA=1"]),
        spec("c0_8_smallest", C0_8 + ["WS2812_PROFILE_SMALLEST"]),
        spec("c0_8_smallest_byte", C0_8 + ["WS2812_PROFILE_SMALLEST", "WS2812_USE_BYTE_DMA=1"]),
        spec("c0_8_balanced", C0_8 + ["WS2812_PROFILE_BALANCED"]),
        spec("c0_8_balanced_direct_max4", C0_8 + ["WS2812_PROFILE_BALANCED", "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=4"]),
        spec("c0_8_runtime_balanced_tim1", C0_8 + ["WS2812_PROFILE_BALANCED", "WS2812_ENABLE_RUNTIME_HANDLES=1",
             "WS2812_MAX_LEDS=4", "WS2812_TIM_CHANNEL=TIM_CHANNEL_1", "BENCH_RUNTIME_HANDLES=1"],
             channel=1, timer_base=TIM1),
        spec("c0_8_runtime_safe_tim1", C0_8 + ["WS2812_ENABLE_RUNTIME_HANDLES=1", "WS2812_MAX_LEDS=4",
             "WS2812_TIM_CHANNEL=TIM_CHANNEL_1", "WS2812_ENABLE_LEGACY_INIT=0", "BENCH_RUNTIME_HANDLES=1"],
             channel=1, timer_base=TIM1),
        spec("c0_8_runtime_direct_tim1", C0_8 + ["WS2812_PROFILE_BALANCED", "WS2812_ENABLE_RUNTIME_HANDLES=1",
             "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=4", "WS2812_TIM_CHANNEL=TIM_CHANNEL_1",
             "BENCH_RUNTIME_HANDLES=1"], channel=1, timer_base=TIM1),
        spec("c0_8_fixed2", C0_8 + ["WS2812_PROFILE_FASTEST", "WS2812_FIXED_LED_COUNT=2"]),
        spec("c0_8_legacy_alias", C0_8 + ["WS2812_LED_COUNT=2"]),
        spec("c0_8_legacy_off", C0_8 + ["WS2812_ENABLE_LEGACY_INIT=0"]),
        spec("c0_8_timeout", C0_8 + ["WS2812_SEND_TIMEOUT_MARGIN_MS=1", "WS2812_WAIT_EVENT=0"]),
        spec("c0_8_lean_fixed2", C0_8 + ["WS2812_PROFILE_FASTEST", "WS2812_USE_DIRECT_TIM_START=0",
             "WS2812_FIXED_LED_COUNT=2", "WS2812_INIT_CLEAR_UNROLL=2",
             "WS2812_ASSUME_INITIALIZED=1", "WS2812_ENABLE_DSB=0"]),
        spec("c0_8_bad_duty_low", ["WS2812_PWM_HIGH_0=1", "WS2812_PWM_HIGH_1=6"], expect_init_error=True),
        spec("c0_8_bad_duty_high", ["WS2812_PWM_HIGH_0=3", "WS2812_PWM_HIGH_1=9"], expect_init_error=True),
    ]


def negative_specs():
    return [
        spec("negative_channel5", C0_8 + ["WS2812_TIM_CHANNEL=TIM_CHANNEL_5"]),
        spec("negative_reset43", C0_8 + ["WS2812_RESET_SLOTS=43"]),
        spec("negative_odd_leading", C0_8 + ["WS2812_LEADING_SLOTS=1"]),
        spec("negative_byte_compare", ["WS2812_USE_BYTE_DMA=1", "WS2812_PWM_HIGH_0=18", "WS2812_PWM_HIGH_1=256"]),
        spec("negative_fixed_over_max", C0_8 + ["WS2812_MAX_LEDS=2", "WS2812_FIXED_LED_COUNT=3"]),
        spec("negative_assume_runtime_frame", C0_8 + ["WS2812_ASSUME_INITIALIZED=1"]),
    ]


def compile_cpp(gcc, base_spec):
    flags = common_flags(base_spec["device"], Path(base_spec.get("driver_dir", SRC.parent.parent)),
                         gcc, base_spec["defines"], True, base_spec["arr"], base_spec["core_hz"],
                         base_spec["channel"], False)
    flags = [x for x in flags if x != "-std=c99"] + ["-std=c++11"]
    output = OUT / f"{base_spec['tag']}_cpp{'' if gcc == '14' else '_gcc13'}.o"
    subprocess.run([tool(gcc, "g++"), *flags, "-c", SRC / "legacy_cpp.cpp", "-o", output], check=True)
    return str(output)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gcc", choices=("13", "14"), default="14")
    ap.add_argument("--frames", type=int, default=1006)
    ap.add_argument("--only", action="append")
    args = ap.parse_args()
    results = []
    specs = matrix_specs()
    for item in specs:
        if args.only and item["tag"] not in args.only:
            continue
        print(f"MATRIX GCC{args.gcc} {item['tag']}", flush=True)
        built = build_spec(item, args.gcc, full=False)
        try:
            result = verify_config(built, args.frames)
        except Exception as error:
            result = {"tag": built["tag"], "status": "FAIL", "error": f"{type(error).__name__}: {error}"}
            print(f"  FAIL {result['error']}", flush=True)
        else:
            print(f"  PASS ({result['frames']} streams)", flush=True)
        result["build"] = built
        results.append(result)
    if not args.only:
        for item in negative_specs():
            print(f"NEGATIVE GCC{args.gcc} {item['tag']}", flush=True)
            try:
                build_spec(item, args.gcc, full=False)
            except subprocess.CalledProcessError:
                result = {"tag": item["tag"] + ("" if args.gcc == "14" else "_gcc13"), "status": "PASS",
                          "expected": "compile rejection"}
                print("  PASS (compile rejected)", flush=True)
            else:
                result = {"tag": item["tag"], "status": "FAIL", "error": "invalid configuration compiled"}
                print("  FAIL (compiled)", flush=True)
            results.append(result)
        cpp_bases = [spec("c0_8_cpp", C0_8),
                     spec("c0_8_cpp_compact", C0_8 + ["WS2812_PROFILE_COMPACT"]),
                     spec("c0_8_cpp_legacy_off", C0_8 + ["WS2812_ENABLE_LEGACY_INIT=0"]),
                     spec("c0_8_cpp_runtime", C0_8 + ["WS2812_ENABLE_RUNTIME_HANDLES=1"])]
        for item in cpp_bases:
            try:
                output = compile_cpp(args.gcc, item)
            except subprocess.CalledProcessError:
                result = {"tag": item["tag"], "status": "FAIL", "error": "C++ compile failed"}
                print(f"  FAIL C++ {item['tag']}", flush=True)
            else:
                result = {"tag": item["tag"] + ("" if args.gcc == "14" else "_gcc13"),
                          "status": "PASS", "cpp_object": output}
                print(f"  PASS C++ {item['tag']}", flush=True)
            results.append(result)
    destination = OUT / f"matrix_gcc{args.gcc}.json"
    if args.only and destination.exists():
        try:
            previous = json.loads(destination.read_text())
        except Exception:
            previous = []
        by_tag = {x["tag"]: x for x in previous if isinstance(x, dict) and "tag" in x}
        by_tag.update({x["tag"]: x for x in results})
        results = list(by_tag.values())
    destination.write_text(json.dumps(results, indent=2))
    print(f"WROTE {destination}")
    return 1 if any(x["status"] != "PASS" for x in results) else 0


if __name__ == "__main__":
    sys.exit(main())
