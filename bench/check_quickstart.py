#!/usr/bin/env python3
"""Compile the README quick-start for the documented C0 and G0 setups."""
import subprocess
import sys
from build import REFS, OUT, common_flags, tool

SOURCE = r"""
#include "main.h"
#include "ws2812.h"

int main(void)
{
    WS2812_Init(1);
    WS2812_SetLED(0, 0, 64, 255);
    WS2812_Send();
    for (;;)
    {
    }
}
"""


def main():
    configurations = [
        ("c0", 9, 8000000, 3, ["WS2812_MAX_LEDS=4", "WS2812_PWM_HIGH_0=3", "WS2812_PWM_HIGH_1=6"]),
        ("g0", 79, 64000000, 4, [
            "WS2812_MAX_LEDS=4", "WS2812_PWM_HIGH_0=24", "WS2812_PWM_HIGH_1=48",
            "WS2812_TIM_CHANNEL=TIM_CHANNEL_4", "WS2812_DMA_HANDLE=hdma_tim3_up",
            "WS2812_DMA_INSTANCE=DMA1_Channel1", "WS2812_DMA_IRQ=DMA1_Channel1_IRQn",
        ]),
    ]
    for gcc in ("14", "13"):
        for device, arr, clock, channel, defines in configurations:
            flags = common_flags(device, REFS["optimized"], gcc, defines, True, arr, clock, channel, False)
            output = OUT / f"quickstart_{device}_gcc{gcc}.o"
            subprocess.run([tool(gcc, "gcc"), *flags, "-x", "c", "-", "-c", "-o", output],
                           input=SOURCE, text=True, check=True)
            print(f"PASS GCC{gcc} {device} quick start")
    return 0


if __name__ == "__main__":
    sys.exit(main())
