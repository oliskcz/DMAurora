#!/usr/bin/env python3
"""Unicorn loader for executing the actual compiled Thumb driver."""
from __future__ import annotations
import bisect
import struct
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3

FLASH_BASE = 0x08000000
FLASH_SIZE = 0x10000
RAM_BASE = 0x20000000
RAM_SIZE = 0x9000
STACK_TOP = RAM_BASE + RAM_SIZE - 8
PERIPH = ((0x40000000, 0x30000),)


def load_symbols(path):
    result = {}
    with open(path, "rb") as stream:
        elf = ELFFile(stream)
        for section_name in (".symtab", ".dynsym"):
            section = elf.get_section_by_name(section_name)
            if section is None:
                continue
            for symbol in section.iter_symbols():
                if symbol.name and symbol["st_size"] > 0:
                    value = symbol["st_value"]
                    if symbol["st_info"]["type"] == "STT_FUNC":
                        value &= ~1
                    result[symbol.name] = (value, symbol["st_size"])
    return result


def load_segments(path):
    with open(path, "rb") as stream:
        elf = ELFFile(stream)
        return [(segment["p_paddr"], segment.data()) for segment in elf.iter_segments()
                if segment["p_type"] == "PT_LOAD" and segment.data()]


class Runner:
    def __init__(self, elf_path, count_code=False):
        self.elf_path = str(elf_path)
        self.syms = load_symbols(self.elf_path)
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.uc.mem_map(FLASH_BASE, FLASH_SIZE)
        self.uc.mem_map(RAM_BASE, RAM_SIZE)
        for base, size in PERIPH:
            self.uc.mem_map(base, size)
        for address, data in load_segments(self.elf_path):
            self.uc.mem_write(address, data)
        self.ranges = sorted((address, address + size, name) for name, (address, size) in self.syms.items())
        self.starts = [entry[0] for entry in self.ranges]
        self.counts = {}
        self.total = 0
        self.hit_error = False
        self.count_code = count_code
        self._count_hook = None
        self._error_hook = None
        if "Error_Handler" in self.syms:
            error = self.sym("Error_Handler")
            self._error_hook = self.uc.hook_add(UC_HOOK_CODE, self._on_error, None, error, error + 1)
        if count_code:
            self._count_hook = self.uc.hook_add(UC_HOOK_CODE, self._on_code, None,
                                                FLASH_BASE, FLASH_BASE + FLASH_SIZE)

    def close(self):
        for hook in (self._count_hook, self._error_hook):
            if hook is not None:
                try:
                    self.uc.hook_del(hook)
                except Exception:
                    pass
        self._count_hook = self._error_hook = None

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def sym(self, name):
        return self.syms[name][0]

    def size(self, name):
        return self.syms[name][1]

    def read(self, address, size):
        return bytes(self.uc.mem_read(address, size))

    def write(self, address, data):
        self.uc.mem_write(address, data)

    def read_u32(self, name):
        return struct.unpack("<I", self.read(self.sym(name), 4))[0]

    def write_u32(self, name, value):
        self.write(self.sym(name), struct.pack("<I", value & 0xFFFFFFFF))

    def read_symbol(self, name):
        return self.read(self.sym(name), self.size(name))

    def _on_error(self, uc, _address, _size, _data):
        self.hit_error = True
        if "bench_error_returns" not in self.syms or self.read_u32("bench_error_returns") == 0:
            uc.emu_stop()

    def _on_code(self, _uc, address, _size, _data):
        index = bisect.bisect_right(self.starts, address) - 1
        if index >= 0:
            start, end, name = self.ranges[index]
            if start <= address < end:
                self.counts[name] = self.counts.get(name, 0) + 1
        self.total += 1

    def _start(self, entry, end, instructions=20_000_000):
        self.hit_error = False
        self.uc.reg_write(UC_ARM_REG_SP, STACK_TOP)
        self.uc.reg_write(UC_ARM_REG_LR, end | 1)
        self.uc.emu_start(entry | 1, end, 0, instructions)
        pc = self.uc.reg_read(UC_ARM_REG_PC) & ~1
        if self.hit_error or pc == self.sym("Error_Handler"):
            self.hit_error = True
            return False
        if pc != (end & ~1):
            raise RuntimeError(f"unexpected PC 0x{pc:08x}; expected 0x{end & ~1:08x} in {self.elf_path}")
        return True

    def run(self, case_id, frames=1):
        self.write_u32("bench_case", case_id)
        self.write_u32("bench_frames", frames)
        return self._start(self.sym("bench_main"), self.sym("bench_end"))

    def call(self, name, *args, instructions=20_000_000):
        regs = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)
        for register, value in zip(regs, args):
            self.uc.reg_write(register, value & 0xFFFFFFFF)
        return self._start(self.sym(name), self.sym("bench_end"), instructions)

    def driver_instructions(self):
        return sum(value for name, value in self.counts.items()
                   if name.startswith("WS2812") or name == "HueToRGB")

    def result(self):
        return {"counts": dict(sorted(self.counts.items())), "total": self.total,
                "driver": self.driver_instructions(),
                "dma_len": self.read_u32("bench_dma_len") if "bench_dma_len" in self.syms else 0,
                "dma_starts": self.read_u32("bench_dma_starts") if "bench_dma_starts" in self.syms else 0,
                "delay_ms": self.read_u32("bench_delay_ms") if "bench_delay_ms" in self.syms else 0,
                "hit_error": self.hit_error}
