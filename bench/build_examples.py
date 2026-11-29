#!/usr/bin/env python3
"""Compile every public example with both supported GCC versions."""
from pathlib import Path
import subprocess
import sys
from build import OUT, HERE, LIB, REFS, SRC, common_flags, tool

COMMON = ["WS2812_PROFILE_BALANCED", "WS2812_USE_DIRECT_TIM_START=1", "WS2812_MAX_LEDS=4",
          "WS2812_PWM_HIGH_0=3", "WS2812_PWM_HIGH_1=6"]
EXAMPLES = [
    ("01_one_led", LIB / "examples/01_one_led/one_led.c", []),
    ("02_multi_led", LIB / "examples/02_multi_led/multi_led.c", []),
    ("03_brightness_fade", LIB / "examples/03_brightness_fade/brightness_fade.c", []),
    ("04_rainbow", LIB / "examples/04_rainbow/rainbow.c", ["WS2812_ENABLE_HUETORGB=1"]),
    ("05_runtime_handles", LIB / "examples/05_runtime_handles/runtime_handles.c",
     ["WS2812_ENABLE_RUNTIME_HANDLES=1"]),
]


def main():
    for gcc in ("14", "13"):
        for name, source, extra in EXAMPLES:
            flags = common_flags("c0", REFS["optimized"], gcc, COMMON + extra,
                                 True, 9, 8000000, 3, False)
            flags.append(f"-I{LIB / 'examples'}")
            output = OUT / f"example_{name}_gcc{gcc}.o"
            subprocess.run([tool(gcc, "gcc"), *flags, "-c", source, "-o", output], check=True)
            print(f"PASS GCC{gcc} {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
