#!/usr/bin/env python3
"""Golden-model, edge-case and fault-injection verification of ARM driver ELFs."""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import struct
import sys
from emulate import Runner
from unicorn.arm_const import UC_ARM_REG_R0

HERE = Path(__file__).resolve().parent
OUT = HERE / "out"
TIM3 = 0x40000400
TIM1 = 0x40012C00
RCC_CFGR = 0x40021008
HAL_CHANNEL = {1: 0, 2: 4, 3: 8, 4: 12}
CR1, SMCR, DIER, CCMR1, CCMR2, CCER = 0x00, 0x08, 0x0C, 0x18, 0x1C, 0x20
PSC, ARR = 0x28, 0x2C
CCR_OFFSET = {1: 0x34, 2: 0x38, 3: 0x3C, 4: 0x40}
CC_ENABLE = {1: 1 << 0, 2: 1 << 4, 3: 1 << 8, 4: 1 << 12}
CC_POLARITY = {1: 1 << 1, 2: 1 << 5, 3: 1 << 9, 4: 1 << 13}
ALL_CC_ENABLE = 0x1111
TIM_DMA_UPDATE = 0x0100


def defines_of(spec):
    result = {}
    for item in spec.get("defines", []):
        key, separator, value = item.partition("=")
        result[key] = value if separator else "1"
    return result


def config_of(spec):
    d = defines_of(spec)
    compact = "WS2812_PROFILE_COMPACT" in d
    fastest = "WS2812_PROFILE_FASTEST" in d
    smallest = "WS2812_PROFILE_SMALLEST" in d
    balanced = "WS2812_PROFILE_BALANCED" in d
    cfg = {
        "max": 8 if (compact or fastest or smallest or balanced) else 16,
        "leading": 0, "reset": 80, "byte": 0, "t0": 18, "t1": 36,
        "hue": 1, "fixed": 0, "validate": 1, "exclusive": 1,
        "safe_restart": 0 if (compact or fastest or smallest or balanced) else 1,
        "direct": 1 if (compact or fastest or smallest or balanced) else 0,
        "busy": 0 if (compact or fastest or smallest or balanced) else 1,
        "dma_error": 0 if (compact or fastest or smallest or balanced) else 1,
        "setter_compare": 0 if (compact or fastest or smallest or balanced) else 1,
        "legacy": 1, "wait_event": 1, "timeout": 0,
        "assume": 0, "dsb": 1, "init_gpio": 0 if (fastest or smallest or balanced) else 1,
        "cleanup": 0 if (compact or fastest or smallest or balanced) else 1,
        "dirty": 1,
        "channel": int(spec.get("channel", 3)),
        "runtime": 0,
        "timer_base": TIM3,
        "arr": int(spec.get("arr", 59)), "psc": int(spec.get("psc", 0)),
        "core_hz": int(spec.get("core_hz", 48000000)),
        "expect_init_error": bool(spec.get("expect_init_error", False)),
    }
    if fastest or smallest or balanced:
        cfg["validate"] = cfg["exclusive"] = 0
        cfg["hue"] = cfg["legacy"] = 0
    if balanced:
        cfg["direct"] = 0
    mapping = {
        "WS2812_MAX_LEDS": ("max", int), "WS2812_LEADING_SLOTS": ("leading", int),
        "WS2812_RESET_SLOTS": ("reset", int), "WS2812_USE_BYTE_DMA": ("byte", int),
        "WS2812_PWM_HIGH_0": ("t0", int), "WS2812_PWM_HIGH_1": ("t1", int),
        "WS2812_ENABLE_HUETORGB": ("hue", int), "WS2812_FIXED_LED_COUNT": ("fixed", int),
        "WS2812_VALIDATE_TIMING": ("validate", int), "WS2812_REQUIRE_EXCLUSIVE_TIM3": ("exclusive", int),
        "WS2812_SAFE_RESTART": ("safe_restart", int), "WS2812_USE_DIRECT_TIM_START": ("direct", int),
        "WS2812_ENABLE_BUSY_GUARD": ("busy", int), "WS2812_ENABLE_DMA_ERROR_HANDLER": ("dma_error", int),
        "WS2812_ENABLE_SETTER_COMPARE": ("setter_compare", int),
        "WS2812_ENABLE_LEGACY_INIT": ("legacy", int), "WS2812_WAIT_EVENT": ("wait_event", int),
        "WS2812_WAIT_WFI": ("wait_event", int),
        "WS2812_SEND_TIMEOUT_MARGIN_MS": ("timeout", int),
        "WS2812_ASSUME_INITIALIZED": ("assume", int), "WS2812_ENABLE_DSB": ("dsb", int),
        "WS2812_INIT_GPIO": ("init_gpio", int),
        "WS2812_START_FAILURE_CLEANUP": ("cleanup", int),
        "WS2812_ENABLE_DIRTY_SKIP": ("dirty", int),
        "WS2812_ENABLE_RUNTIME_HANDLES": ("runtime", int),
    }
    for key, (name, cast) in mapping.items():
        if key in d:
            cfg[name] = cast(d[key], 0) if cast is int else cast(d[key])
    if "WS2812_LED_COUNT" in d and "WS2812_MAX_LEDS" not in d:
        cfg["max"] = int(d["WS2812_LED_COUNT"], 0)
    if cfg["runtime"]:
        cfg["timer_base"] = int(spec.get("timer_base", TIM1))
    if cfg["fixed"]:
        if "WS2812_MAX_LEDS" in d or "WS2812_LED_COUNT" in d:
            cfg["max"] = max(cfg["max"], cfg["fixed"])
        elif compact or fastest or smallest or balanced:
            cfg["max"] = 8
        else:
            cfg["max"] = cfg["fixed"]
    cfg["expected_count"] = cfg["fixed"] or min(2, cfg["max"])
    return cfg


def p32(runner, address, value):
    runner.write(address, struct.pack("<I", value & 0xFFFFFFFF))


def r32(runner, address):
    return struct.unpack("<I", runner.read(address, 4))[0]


def configure_hw(runner, cfg):
    timer_base = cfg["timer_base"]
    runner.write_u32("htim1" if cfg["runtime"] else "htim3", timer_base)
    runner.write_u32("SystemCoreClock", cfg["core_hz"])
    p32(runner, RCC_CFGR, 0)
    for offset in (CR1, SMCR, DIER, CCMR1, CCMR2, CCER):
        p32(runner, timer_base + offset, 0)
    p32(runner, timer_base + PSC, cfg["psc"])
    p32(runner, timer_base + ARR, cfg["arr"])
    channel = cfg["channel"]
    shift = (channel - 1) * 8
    mode = 0x68 << (shift % 16)
    p32(runner, timer_base + (CCMR1 if channel <= 2 else CCMR2), mode)
    require(runner.call("bench_prepare_tim_handle"), "timer channel-state setup failed")
    require(runner.call("bench_prepare_runtime_handles"), "runtime handle setup failed")
    require(runner.call("bench_prepare_dma_handle"), "DMA MSP setup failed")


def init_driver(runner, cfg, count):
    if cfg["runtime"]:
        return runner.call("WS2812_InitWithHandles", runner.sym("htim1"),
                           HAL_CHANNEL[cfg["channel"]], runner.sym("hdma_runtime"), count)
    return runner.call("WS2812_Init", count)


def new_runner(spec, cfg=None, init=False, count=None):
    cfg = cfg or config_of(spec)
    runner = Runner(spec["elf"])
    configure_hw(runner, cfg)
    if init:
        selected = cfg["expected_count"] if count is None else count
        require(init_driver(runner, cfg, selected), f"Init({selected}) unexpectedly rejected")
        require(get_count(runner) == selected, "GetLedCount differs from Init count")
    return runner


def get_count(runner):
    require(runner.call("WS2812_GetLedCount"), "GetLedCount hit Error_Handler")
    return runner.uc.reg_read(UC_ARM_REG_R0) & 0xFFFF


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def set_led(runner, led, rgb):
    require(runner.call("WS2812_SetLED", led, *rgb), "SetLED hit Error_Handler")


def set_brightness(runner, led, brightness):
    require(runner.call("WS2812_SetBrightness", led, brightness), "SetBrightness hit Error_Handler")


def golden_stream(cfg, count, colors, brightness):
    result = [0] * cfg["leading"]
    for led in range(count):
        red, green, blue = colors[led]
        scale = brightness[led] + 1
        for color in (green, red, blue):
            value = (color * scale) >> 8
            for bit in range(7, -1, -1):
                result.append(cfg["t1"] if ((value >> bit) & 1) else cfg["t0"])
    result += [0] * cfg["reset"]
    return result


def actual_stream(runner, cfg):
    length = runner.read_u32("bench_dma_len")
    source = runner.read_u32("bench_dma_src")
    width = 1 if cfg["byte"] else 2
    raw = runner.read(source, length * width)
    if cfg["byte"]:
        slots = list(raw)
    else:
        slots = list(struct.unpack("<" + "H" * length, raw))
    require(source % 4 == 0, "DMA source is not 32-bit aligned")
    require(runner.read_u32("bench_dma_dst") == cfg["timer_base"] + CCR_OFFSET[cfg["channel"]],
            "DMA destination is not the selected CCR")
    require(runner.read_u32("bench_dma_psize") == 0x100, "DMA peripheral size is not HALFWORD")
    require(runner.read_u32("bench_dma_msize") == (0 if cfg["byte"] else 0x400),
            "DMA memory size does not match byte/halfword mode")
    return slots


def check_send(runner, cfg, count, colors, brightness, context=""):
    starts = runner.read_u32("bench_dma_starts")
    callbacks = runner.read_u32("bench_dma_cplt_callbacks")
    require(runner.call("WS2812_Send"), f"Send hit Error_Handler {context}")
    require(runner.read_u32("bench_dma_starts") == starts + 1, f"Send did not start DMA {context}")
    require(runner.read_u32("bench_dma_cplt_callbacks") == callbacks + 1,
            f"DMA completion callback did not run {context}")
    expected = golden_stream(cfg, count, colors, brightness)
    actual = actual_stream(runner, cfg)
    require(len(actual) == cfg["leading"] + 24 * count + cfg["reset"],
            f"DMA length mismatch {context}: {len(actual)} vs {len(expected)}")
    if actual != expected:
        for index, (got, want) in enumerate(zip(actual, expected)):
            if got != want:
                raise AssertionError(f"slot {index} {context}: got {got}, expected {want}")
        raise AssertionError(f"stream length mismatch {context}")
    # The stub completes DMA inside HAL_DMA_Start_IT, before the subsequent
    # __HAL_TIM_ENABLE_DMA. Real completion happens after that enable. Apply
    # the callback's DIER effect at the realistic point for subsequent Init.
    p32(runner, cfg["timer_base"] + DIER, r32(runner, cfg["timer_base"] + DIER) & ~TIM_DMA_UPDATE)


def verify_preinit_and_invalid(spec, cfg):
    with new_runner(spec, cfg) as runner:
        if not cfg["assume"]:
            require(runner.call("WS2812_Send"), "pre-Init Send hit Error_Handler")
            require(runner.read_u32("bench_dma_starts") == 0, "pre-Init Send started DMA")
        require(get_count(runner) == 0, "pre-Init count is not zero")
    invalid = [0, cfg["max"] + 1]
    if cfg["fixed"]:
        invalid += [x for x in (1, cfg["fixed"] - 1, cfg["fixed"] + 1)
                    if 1 <= x <= cfg["max"] and x != cfg["fixed"]]
    for count in sorted(set(invalid)):
        with new_runner(spec, cfg) as runner:
            require(not init_driver(runner, cfg, count), f"invalid Init({count}) was accepted")


def verify_corpus(spec, cfg, frames=1006):
    colors = [(0, 0, 0)] * cfg["max"]
    brightness = [255] * cfg["max"]
    previous_count = None
    seed = 0x13579BDF
    with new_runner(spec, cfg) as runner:
        for frame in range(frames):
            if cfg["fixed"]:
                count = cfg["fixed"]
            elif frame < 4:
                count = (1, min(2, cfg["max"]), min(3, cfg["max"]), cfg["max"])[frame]
            else:
                count = 1 + ((frame * 7 + frame // 11) % cfg["max"])
            reinit = previous_count != count or frame % 13 == 0 or frame == 0
            if reinit:
                if not init_driver(runner, cfg, count):
                    registers = {name: hex(r32(runner, cfg["timer_base"] + offset)) for name, offset in
                                 (("CR1", CR1), ("SMCR", SMCR), ("DIER", DIER),
                                  ("CCMR1", CCMR1), ("CCMR2", CCMR2), ("CCER", CCER))}
                    raise AssertionError(f"corpus Init({count}) failed at frame {frame}: {registers}")
                brightness = [255] * cfg["max"]
                require(get_count(runner) == count, f"count readback failed at frame {frame}")
            if frame % 10 != 0 or frame == 0:
                for led in range(count):
                    seed ^= (seed << 13) & 0xFFFFFFFF
                    seed ^= seed >> 17
                    seed ^= (seed << 5) & 0xFFFFFFFF
                    seed &= 0xFFFFFFFF
                    if frame < 5:
                        rgb = ((255, 255, 255), (0, 0, 0), (255, 0, 0),
                               (0, 255, 0), (0, 0, 255))[(frame + led) % 5]
                    else:
                        rgb = (seed & 255, (seed >> 8) & 255, (seed >> 16) & 255)
                    set_led(runner, led, rgb)
                    colors[led] = rgb
                    if not (reinit and frame % 3 == 0):
                        level = (0, 1, 127, 254, 255)[(frame + led) % 5]
                        set_brightness(runner, led, level)
                        brightness[led] = level
            check_send(runner, cfg, count, colors, brightness, f"frame {frame}, count {count}")
            previous_count = count
    return frames


def verify_preserve_and_reset(spec, cfg):
    maximum = cfg["expected_count"] if cfg["fixed"] else cfg["max"]
    with new_runner(spec, cfg, init=True, count=maximum) as runner:
        for led in range(maximum):
            set_led(runner, led, ((17 + led) & 255, (83 + led) & 255, (191 + led) & 255))
        colors = [((17 + led) & 255, (83 + led) & 255, (191 + led) & 255) for led in range(maximum)]
        colors += [(0, 0, 0)] * (cfg["max"] - maximum)
        set_brightness(runner, 0, 1)
        small = maximum if cfg["fixed"] else 1
        require(init_driver(runner, cfg, small), "preserve Init shrink failed")
        check_send(runner, cfg, small, colors, [255] * cfg["max"], "preserved colors/reset brightness")
        if "pwm_data" in runner.syms:
            width = 1 if cfg["byte"] else 2
            leading_bytes = cfg["leading"] * width
            runner.write(runner.sym("pwm_data") + leading_bytes,
                         b"\xA5" * (runner.size("pwm_data") - leading_bytes))
            require(init_driver(runner, cfg, small), "reset poison Init failed")
            start = (cfg["leading"] + 24 * small) * width
            reset_raw = runner.read(runner.sym("pwm_data") + start, cfg["reset"] * width)
            require(not any(reset_raw), "Init did not clear the active reset window")
        if not cfg["fixed"] and maximum > 1:
            require(init_driver(runner, cfg, maximum), "reset poison grow failed")
            check_send(runner, cfg, maximum, colors, [255] * cfg["max"], "grow after reset poisoning")


def verify_dirty_and_bounds(spec, cfg):
    count = cfg["expected_count"]
    with new_runner(spec, cfg, init=True, count=count) as runner:
        colors = [(0x12, 0x34, 0x56)] * cfg["max"]
        brightness = [128] * cfg["max"]
        for led in range(count):
            set_led(runner, led, colors[led])
            set_brightness(runner, led, brightness[led])
        check_send(runner, cfg, count, colors, brightness, "dirty setup")
        source = runner.read_u32("bench_dma_src")
        width = 1 if cfg["byte"] else 2
        data_address = source + cfg["leading"] * width
        poison = b"\x5A" * width
        runner.write(data_address, poison)
        check_starts = runner.read_u32("bench_dma_starts")
        if cfg["dirty"] and cfg["setter_compare"]:
            set_led(runner, 0, colors[0])
            set_brightness(runner, 0, brightness[0])
        require(runner.call("WS2812_Send"), "unchanged Send failed")
        require(runner.read_u32("bench_dma_starts") == check_starts + 1,
                "unchanged Send did not transmit")
        if cfg["dirty"]:
            require(runner.read(data_address, width) == poison,
                    "unchanged Send or equal setter re-encoded the frame")
        else:
            require(actual_stream(runner, cfg) == golden_stream(cfg, count, colors, brightness),
                    "dirty-skip-disabled Send did not re-encode the frame")
        cached_color = runner.read_symbol("led_data") if "led_data" in runner.syms else b""
        cached_brightness = runner.read_symbol("led_brightness") if "led_brightness" in runner.syms else b""
        set_led(runner, 255, (1, 2, 3))
        set_brightness(runner, 255, 9)
        if count < 255:
            set_led(runner, count, (1, 2, 3))
            set_brightness(runner, count, 9)
        if cached_color:
            require(runner.read_symbol("led_data") == cached_color, "out-of-range SetLED changed cache")
        if cached_brightness:
            require(runner.read_symbol("led_brightness") == cached_brightness,
                    "out-of-range SetBrightness changed cache")
        changed = (0xFE, 0x80, 0x11)
        colors[0] = changed
        set_led(runner, 0, changed)
        check_send(runner, cfg, count, colors, brightness, "changed after unchanged")


def verify_hue(spec, cfg):
    if not cfg["hue"]:
        return 0
    with new_runner(spec, cfg) as runner:
        for hue in range(256):
            address = 0x20008000
            require(runner.call("HueToRGB", hue, address, address + 1, address + 2),
                    f"HueToRGB({hue}) failed")
            got = tuple(runner.read(address, 3))
            x = hue * 3
            if x < 255:
                want = (255 - x, x, 0)
            elif x < 510:
                x -= 255
                want = (0, 255 - x, x)
            else:
                x -= 510
                want = (x, 0, 255 - x)
            require(got == want, f"HueToRGB({hue}) got {got}, expected {want}")
    return 256


def verify_legacy(spec, cfg):
    if not cfg["legacy"]:
        return
    with new_runner(spec, cfg) as runner:
        require(runner.call("WS2812_InitDefault"), "InitDefault failed")
        expected = cfg["fixed"] if cfg["fixed"] else min(2, cfg["max"])
        require(get_count(runner) == expected, "InitDefault/LED_COUNT alias mismatch")


def verify_timing_faults(spec, cfg):
    if cfg["expect_init_error"]:
        with new_runner(spec, cfg) as runner:
            require(not init_driver(runner, cfg, cfg["expected_count"]),
                    "invalid compare/duty configuration was accepted")
        return
    if not (cfg["validate"] or cfg["exclusive"]):
        return
    channel = cfg["channel"]
    shift = (channel - 1) * 8
    mode = 0x68 << (shift % 16)
    mode_offset = CCMR1 if channel <= 2 else CCMR2
    faults = []
    if cfg["validate"]:
        faults += [
            ("wrong ARR", ARR, cfg["arr"] + 1), ("wrong PSC", PSC, cfg["psc"] + 1),
            ("missing preload", mode_offset, mode & ~(0x08 << (shift % 16))),
            ("fast mode", mode_offset, mode | (0x04 << (shift % 16))),
            ("OCREF clear", mode_offset, mode | (0x80 << (shift % 16))),
            ("wrong PWM mode", mode_offset, (mode & ~(0x70 << (shift % 16))) | (0x70 << (shift % 16))),
            ("wrong channel", mode_offset, mode << 8 if channel in (1, 3) else mode >> 8),
            ("polarity", CCER, CC_POLARITY[channel]), ("slave mode", SMCR, 1),
            ("external clock", SMCR, 1 << 14), ("OPM", CR1, 1 << 3),
            ("UDIS", CR1, 1 << 1), ("center aligned", CR1, 1 << 5),
            ("down counting", CR1, 1 << 4), ("update DMA active", DIER, TIM_DMA_UPDATE),
            ("own channel active", CCER, CC_ENABLE[channel]),
        ]
    if cfg["validate"]:
        faults.append(("OCCS", SMCR, 1 << 3))
    if cfg["exclusive"]:
        other = CC_ENABLE[1 if channel != 1 else 2]
        faults += [("other channel active", CCER, other), ("counter active", CR1, 1)]
    for name, offset, value in faults:
        with new_runner(spec, cfg) as runner:
            p32(runner, cfg["timer_base"] + offset, value)
            require(not init_driver(runner, cfg, cfg["expected_count"]),
                    f"timing/exclusive fault accepted: {name}")
    if cfg["exclusive"]:
        other = CC_ENABLE[1 if channel != 1 else 2]
        with new_runner(spec, cfg, init=True) as runner:
            p32(runner, cfg["timer_base"] + CCER, other)
            before = runner.read(cfg["timer_base"], 0x50)
            require(not runner.call("WS2812_Send"), "Send accepted another active timer channel")
            require(runner.read(cfg["timer_base"], 0x50) == before,
                    "exclusive Send failure modified the timer before reporting")


def verify_returning_handler(spec, cfg):
    with new_runner(spec, cfg, init=True) as runner:
        runner.write_u32("bench_error_returns", 1)
        require(not init_driver(runner, cfg, 0), "returning handler: post-Init invalid count accepted")
        require(get_count(runner) == cfg["expected_count"], "post-Init invalid count changed active count")
        require(runner.call("WS2812_Send"), "post-Init invalid count prevented a valid Send")
    with new_runner(spec, cfg) as runner:
        runner.write_u32("bench_error_returns", 1)
        before = runner.read_symbol("pwm_data") if "pwm_data" in runner.syms else b""
        require(not init_driver(runner, cfg, cfg["max"] + 1),
                "returning handler: invalid count was not reported")
        require(get_count(runner) == 0, "returning handler: invalid count changed active count")
        if before:
            require(runner.read_symbol("pwm_data") == before,
                    "returning handler: invalid count wrote PWM storage")
    if cfg["validate"]:
        with new_runner(spec, cfg) as runner:
            runner.write_u32("bench_error_returns", 1)
            runner.write_u32("htim1" if cfg["runtime"] else "htim3", 0)
            require(not init_driver(runner, cfg, cfg["expected_count"]),
                    "returning handler: NULL timer was not rejected")
    with new_runner(spec, cfg, init=True) as runner:
        runner.write_u32("bench_error_returns", 1)
        runner.write_u32("bench_dma_start_status", 1)
        require(not runner.call("WS2812_Send"), "returning handler: DMA start failure not reported")
        require((r32(runner, cfg["timer_base"] + DIER) & TIM_DMA_UPDATE) == 0,
                "DMA start failure enabled update DMA")
        require((r32(runner, cfg["timer_base"] + CR1) & 1) == 0, "DMA start failure started the timer")
    if not cfg["direct"]:
        with new_runner(spec, cfg, init=True) as runner:
            runner.write_u32("bench_error_returns", 1)
            runner.write_u32("bench_pwm_start_status", 1)
            aborts = runner.read_u32("bench_dma_aborts")
            require(not runner.call("WS2812_Send"), "returning handler: PWM start failure not reported")
            if cfg["cleanup"]:
                require((r32(runner, cfg["timer_base"] + DIER) & TIM_DMA_UPDATE) == 0,
                        "PWM start failure left update DMA enabled")
                require(runner.read_u32("bench_dma_aborts") > aborts,
                        "PWM start failure did not abort the armed DMA")
                runner.write_u32("bench_pwm_start_status", 0)
                require(runner.call("WS2812_Send"), "Send could not recover after PWM start failure")
    if cfg["timeout"]:
        with new_runner(spec, cfg, init=True) as runner:
            runner.write_u32("bench_error_returns", 1)
            runner.write_u32("bench_complete_dma", 0)
            runner.write_u32("bench_tick_step", 1000)
            require(not runner.call("WS2812_Send", instructions=2_000_000),
                    "returning handler: timeout did not return")


def verify_error_timeout_and_wfe(spec, cfg):
    send_bytes = b""
    with new_runner(spec, cfg) as runner:
        send_bytes = runner.read_symbol("WS2812_Send")
    if cfg["wait_event"]:
        require(b"\x20\xbf" in send_bytes, "WFE wait was configured but no WFE opcode exists")
    require(b"\x30\xbf" not in send_bytes, "WFI opcode found; only WFE is permitted")
    if cfg["wait_event"]:
        # Unicorn currently raises UC_ERR_INSN_INVALID on Cortex-M0+ WFE.
        # Presence/absence is verified statically above; timeout execution uses
        # the explicit WAIT_EVENT=0 configuration.
        pass
    if cfg["dma_error"]:
        with new_runner(spec, cfg, init=True) as runner:
            runner.write_u32("bench_dma_error", 1)
            require(not runner.call("WS2812_Send"), "DMA transfer error was not reported")
    if cfg["timeout"]:
        with new_runner(spec, cfg, init=True) as runner:
            runner.write_u32("bench_complete_dma", 0)
            runner.write_u32("bench_tick_step", 1)
            slots = cfg["leading"] + 24 * cfg["expected_count"] + cfg["reset"]
            timeout_ms = (slots + 799) // 800 + cfg["timeout"]
            require(not runner.call("WS2812_Send", instructions=2_000_000), "timeout did not fire")
            require(runner.read_u32("bench_dma_aborts") != 0, "timeout did not abort DMA")
            require(runner.read_u32("bench_tick_calls") == timeout_ms + 1,
                    "timeout ms value differs from ceil(slots/800)+margin")
    if cfg["direct"]:
        if not cfg["exclusive"]:
            other = CC_ENABLE[1 if cfg["channel"] != 1 else 2]
            with new_runner(spec, cfg, init=True) as runner:
                p32(runner, cfg["timer_base"] + CCER, other)
                require(runner.call("WS2812_Send"), "direct CCER-preservation Send failed")
                require((r32(runner, cfg["timer_base"] + CCER) & other) != 0,
                        "direct stop cleared another channel's enable bit")
                require((r32(runner, cfg["timer_base"] + CR1) & 1) != 0,
                        "direct stop cleared CEN while another CCER bit was active")
        with new_runner(spec, cfg, init=True) as runner:
            require(runner.call("WS2812_Send"), "direct Send failed")
            snapshot_function = "bench_snapshot_runtime_states" if cfg["runtime"] else "bench_snapshot_channel_states"
            states_symbol = "bench_runtime_channel_states" if cfg["runtime"] else "bench_channel_states"
            require(runner.call(snapshot_function), "state snapshot failed")
            states = struct.unpack("<4I", runner.read_symbol(states_symbol))
            require(states[cfg["channel"] - 1] == 1, "direct stop did not restore HAL READY state")
            require((r32(runner, cfg["timer_base"] + CCER) & CC_ENABLE[cfg["channel"]]) == 0,
                    "direct stop left own channel enabled")
            require((r32(runner, cfg["timer_base"] + CR1) & 1) == 0, "direct stop left CEN set")


def verify_config(spec, frames=1006, full_faults=True):
    cfg = config_of(spec)
    verify_preinit_and_invalid(spec, cfg)
    verify_timing_faults(spec, cfg)
    if not cfg["expect_init_error"]:
        verify_corpus(spec, cfg, frames)
        verify_preserve_and_reset(spec, cfg)
        verify_dirty_and_bounds(spec, cfg)
        verify_hue(spec, cfg)
        verify_legacy(spec, cfg)
        verify_returning_handler(spec, cfg)
        verify_error_timeout_and_wfe(spec, cfg)
    return {"tag": spec["tag"], "status": "PASS", "frames": 0 if cfg["expect_init_error"] else frames,
            "hue_values": 0 if cfg["expect_init_error"] or not cfg["hue"] else 256,
            "config": cfg}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build_json")
    ap.add_argument("--only", action="append")
    ap.add_argument("--frames", type=int, default=1006)
    ap.add_argument("--quick-faults", action="store_true")
    args = ap.parse_args()
    specs = json.loads(Path(args.build_json).read_text())
    results = []
    for spec in specs:
        if args.only and spec["tag"] not in args.only:
            continue
        if not spec.get("modern", spec.get("driver") in (None, "optimized")):
            continue
        print(f"VERIFY {spec['tag']} ({args.frames} streams)", flush=True)
        try:
            result = verify_config(spec, args.frames, not args.quick_faults)
        except Exception as error:
            result = {"tag": spec["tag"], "status": "FAIL", "error": f"{type(error).__name__}: {error}"}
            print(f"  FAIL {result['error']}", flush=True)
        else:
            print("  PASS", flush=True)
        results.append(result)
    destination = Path(args.build_json).with_name(Path(args.build_json).stem.replace("build_", "verify_") + ".json")
    destination.write_text(json.dumps(results, indent=2))
    print(f"WROTE {destination}")
    return 1 if any(x["status"] != "PASS" for x in results) else 0


if __name__ == "__main__":
    sys.exit(main())
