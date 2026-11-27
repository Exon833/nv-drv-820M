#!/usr/bin/env python3
"""Peek 32-bit MMIO registers in an NVIDIA GPU's BAR0 (root; unbind the driver first).

usage: sudo python3 -I nvpeek.py [--dev 0000:08:00.0] REG [REG ...]   (hex offsets)
This tool only ever reads.
"""
import argparse, ctypes, mmap, os, sys

BAR0_SIZE = 16 << 20

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dev", default="0000:08:00.0")
    ap.add_argument("regs", nargs="+", type=lambda s: int(s, 16))
    a = ap.parse_args()
    for r in a.regs:
        if r % 4 or r >= BAR0_SIZE:
            sys.exit(f"bad register 0x{r:x}: must be 4-byte aligned and < 16MiB")
    fd = os.open(f"/sys/bus/pci/devices/{a.dev}/resource0", os.O_RDWR | os.O_SYNC)
    try:
        # writable mapping only because ctypes.from_buffer requires one; we never store
        m = mmap.mmap(fd, BAR0_SIZE, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE)
        for r in a.regs:
            v = ctypes.c_uint32.from_buffer(m, r).value  # single aligned 32-bit load
            tag = "  <- PRIVRING fault value" if (v & 0xfff00000) == 0xbad00000 else ""
            print(f"0x{r:06x} = 0x{v:08x}{tag}")
    finally:
        os.close(fd)

if __name__ == "__main__":
    main()
