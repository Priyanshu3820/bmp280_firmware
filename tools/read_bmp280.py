#!/usr/bin/env python3
"""Read BMP280 temperature/pressure from the running STM32 over SWD.

No USB-TTL adapter needed: the ST-Link is used to peek at two globals in RAM
that the firmware updates every 500 ms.

Usage:
    ./tools/read_bmp280.py
    ./tools/read_bmp280.py --interval 1
    ./tools/read_bmp280.py --count 5
"""

import argparse
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ELF = PROJECT_ROOT / "build" / "BMP280_firmware.elf"

OPENOCD_ARGS = [
    "-f", "interface/stlink.cfg",
    "-f", "target/stm32f1x.cfg",
]


def symbol_address(elf: Path, name: str) -> int:
    out = subprocess.check_output(["arm-none-eabi-nm", str(elf)], text=True)
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2] == name:
            return int(parts[0], 16)
    raise SystemExit(f"symbol '{name}' not found in {elf}")


def read_words(addrs):
    """Halt the core, read one 32-bit word per address, resume."""
    cmds = ["init", "halt"]
    cmds += [f"mdw 0x{a:08X} 1" for a in addrs]
    cmds += ["resume", "shutdown"]

    cmd = ["openocd", *OPENOCD_ARGS]
    for c in cmds:
        cmd += ["-c", c]

    proc = subprocess.run(
        cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    words = {}
    for line in proc.stdout.splitlines():
        m = re.match(r"0x([0-9a-fA-F]+):\s+([0-9a-fA-F]{8})", line)
        if m:
            words[int(m.group(1), 16)] = int(m.group(2), 16)
    return [words.get(a) for a in addrs]


def word_to_float(word: int) -> float:
    return struct.unpack("<f", struct.pack("<I", word))[0]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--elf", type=Path, default=DEFAULT_ELF)
    ap.add_argument("--interval", type=float, default=2.0,
                    help="seconds between samples (default: 2)")
    ap.add_argument("--count", type=int, default=0,
                    help="number of samples, 0 = infinite (default: 0)")
    args = ap.parse_args()

    if not args.elf.exists():
        raise SystemExit(f"ELF not found: {args.elf} (run 'make' first)")

    addr_t = symbol_address(args.elf, "g_temperature_c")
    addr_p = symbol_address(args.elf, "g_pressure_pa")

    print(f"# {args.elf}")
    print(f"# g_temperature_c @ 0x{addr_t:08X}")
    print(f"# g_pressure_pa   @ 0x{addr_p:08X}")
    print("# Ctrl+C to stop\n")

    n = 0
    try:
        while args.count == 0 or n < args.count:
            vals = read_words([addr_t, addr_p])
            if None in vals:
                print("read failed - is the board running and ST-Link connected?")
            else:
                t = word_to_float(vals[0])
                p = word_to_float(vals[1])
                alt = (44330.0 * (1.0 - (p / 101325.0) ** 0.1903)
                       if p > 0.0 else 0.0)
                print(f"T = {t:6.2f} C | P = {p / 100.0:8.2f} hPa | "
                      f"Alt = {alt:6.1f} m")
            n += 1
            if args.count == 0 or n < args.count:
                time.sleep(args.interval)
    except KeyboardInterrupt:
        print("\nstopped")
    return 0


if __name__ == "__main__":
    sys.exit(main())
