#!/usr/bin/env python3
"""Run clean-room EV6 Clipper firmware & PALcode verification tests via SRM BOOT DKA0."""

import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FW_DIR = os.path.dirname(HERE)
SIM = os.path.abspath(os.path.join(FW_DIR, "..", "..", "..", "BIN", "clipper"))
FW_ELF = os.path.join(FW_DIR, "build", "clipper_fw.elf")
TEST_BIN = os.path.join(HERE, "build", "pal_ev6_verify.bin")


def build_srm_boot_disk(payload: bytes, out_disk: str) -> None:
    sec_cnt = (len(payload) + 511) // 512
    padded = payload.ljust(sec_cnt * 512, b"\x00")
    bb = bytearray(512)
    struct.pack_into("<QQQ", bb, 480, sec_cnt, 1, 0)
    chk = sum(struct.unpack("<63Q", bb[:504])) & 0xFFFFFFFFFFFFFFFF
    struct.pack_into("<Q", bb, 504, chk)
    with open(out_disk, "wb") as f:
        f.write(bb)
        f.write(padded)


def main() -> int:
    if not os.path.exists(SIM) or not os.path.exists(FW_ELF) or not os.path.exists(TEST_BIN):
        print("ERROR: simulator, firmware, or test binary missing", file=sys.stderr)
        return 1

    with tempfile.NamedTemporaryFile(suffix=".dsk", delete=False) as tf:
        disk_path = tf.name

    try:
        build_srm_boot_disk(open(TEST_BIN, "rb").read(), disk_path)
        script = (
            f"set cpu 256m\n"
            f"attach dka0 {disk_path}\n"
            f"load {FW_ELF}\n"
            f"dep palmode 1\n"
            f"dep pc 10000\n"
            f'expect ">>> " send "BOOT DKA0\\r"; continue\n'
            f"go\n"
            f"quit\n"
        )
        proc = subprocess.run([SIM], input=script, text=True, capture_output=True, timeout=15)
        out = proc.stdout + proc.stderr
        print(out)
        if "ALL CLEAN-ROOM EV6 CLIPPER TESTS PASSED" not in out:
            print("FAIL: expected pass banner not found", file=sys.stderr)
            return 1
        return 0
    finally:
        if os.path.exists(disk_path):
            os.unlink(disk_path)


if __name__ == "__main__":
    sys.exit(main())
