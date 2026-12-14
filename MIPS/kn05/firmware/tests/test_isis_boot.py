#!/usr/bin/env python3
# test_isis_boot.py: DECsystem 5800 Series (KN5800 / Isis) XMI/VAXBI SMP
#                    Firmware, KDM70 UQSSP, and Multi-CPU Verification
#
# Copyright (c) 2026, Richard Fogle
# SPDX-License-Identifier: BSD-3-Clause
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice,
#    this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright notice,
#    this list of conditions and the following disclaimer in the documentation
#    and/or other materials provided with the distribution.
# 3. Neither the name of the copyright holder nor the names of its
#    contributors may be used to endorse or promote products derived from
#    this software without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
# AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
# ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
# LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
# CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
# SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
# INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
# CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
# ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
# POSSIBILITY OF SUCH DAMAGE.

import os
import pty
import select
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_timeout import install_watchdog, popen_tracked, safe_close_proc

REPO_ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", ".."))
SIMH = os.path.join(REPO_ROOT, "BIN", "isis")
REX = os.path.join(REPO_ROOT, "MIPS", "kn05", "firmware", "build", "kn5800_rex.bin")


def find_image(subpath: str, filename: str) -> str:
    env_dir = os.environ.get("SIMH_IMAGES_DIR")
    candidates = []
    if env_dir:
        candidates.extend([os.path.join(env_dir, subpath, filename), os.path.join(env_dir, filename)])
    candidates.extend([
        os.path.join(REPO_ROOT, "..", "simh-images", subpath, filename),
        os.path.join(REPO_ROOT, "..", "simh-images", filename),
        os.path.join(REPO_ROOT, "3MAX+", filename),
    ])
    for c in candidates:
        if os.path.exists(c):
            return c
    return candidates[0]


ULTRIX_IMG = find_image("Ultrix", "Ultrix_RISC_4.5.img")


def close_proc(proc, master):
    safe_close_proc(proc, master)


def run_case(name: str, cpu_cmds: str, expected_xmi: str, tmp_disk: str):
    master, slave = pty.openpty()
    proc = popen_tracked([SIMH], stdin=slave, stdout=slave, stderr=slave, close_fds=True)
    os.close(slave)
    buf = bytearray()

    def read_until(pat: bytes, tout: float, start: int = 0) -> bool:
        t0 = time.monotonic()
        while time.monotonic() - t0 < tout:
            r, _, _ = select.select([master], [], [], 0.05)
            if r:
                chunk = os.read(master, 4096)
                if not chunk:
                    return False
                buf.extend(chunk)
                if pat in buf[start:]:
                    return True
        return False

    try:
        if not read_until(b"sim>", 5.0):
            raise RuntimeError(f"[{name}] Timed out waiting for sim>")
        cmds = (
            f"{cpu_cmds}\n"
            f"SHOW KN5800\n"
            f"SET RQ0 RAUSER\n"
            f"ATTACH -R RQ0 {tmp_disk}\n"
            f"LOAD -R {REX}\n"
            f"GO\n"
        )
        os.write(master, cmds.encode("ascii"))
        if not read_until(b">> ", 5.0):
            raise AssertionError(f"[{name}] Timed out waiting for REX >>:\n{buf.decode('latin1', 'replace')[-800:]}")
        out = buf.decode("latin1", errors="replace")
        if expected_xmi not in out:
            raise AssertionError(f"[{name}] Expected {expected_xmi!r} in SHOW KN5800:\n{out}")

        mark = len(buf)
        os.write(master, b"boot 0/ra0/vmunix\r")
        # Expect KDM70 UQSSP ONLINE + READ to read sector 0 (which has no DEC bootblock magic -> ?Boot failed)
        if not read_until(b"?Boot failed", 10.0, mark):
            raise AssertionError(f"[{name}] Expected KDM70 bootblock check:\n{buf[mark:].decode('latin1', 'replace')[-800:]}")
        print(f"[{name}] REX + XMI + KDM70 UQSSP PASSED!")
    finally:
        close_proc(proc, master)


def run_ultrix_boot():
    if not os.path.exists(ULTRIX_IMG):
        raise FileNotFoundError(f"ULTRIX image not found: {ULTRIX_IMG}")
    master, slave = pty.openpty()
    proc = popen_tracked([SIMH], stdin=slave, stdout=slave, stderr=slave, close_fds=True)
    os.close(slave)
    buf = bytearray()

    def read_until(pat: bytes, tout: float, start: int = 0) -> bool:
        t0 = time.monotonic()
        while time.monotonic() - t0 < tout:
            r, _, _ = select.select([master], [], [], 0.05)
            if r:
                chunk = os.read(master, 4096)
                if not chunk:
                    return False
                buf.extend(chunk)
                if pat in buf[start:]:
                    return True
        return False

    try:
        if not read_until(b"sim>", 5.0):
            raise RuntimeError("[isis-ultrix-4.5] Timed out waiting for sim>")
        cmds = (
            f"SET CPU 64M\n"
            f"SET CPU 1CPU\n"
            f"SET RQ0 RAUSER\n"
            f"ATTACH -R RQ0 {ULTRIX_IMG}\n"
            f"LOAD -R {REX}\n"
            f"GO\n"
        )
        os.write(master, cmds.encode("ascii"))
        if not read_until(b">> ", 5.0):
            raise RuntimeError("[isis-ultrix-4.5] Timed out waiting for REX >>")
        os.write(master, b"boot 0/ra0/vmunix\r")
        if not read_until(b"Enter your choice: ", 45.0):
            raise AssertionError(
                f"[isis-ultrix-4.5] Timed out waiting for ULTRIX menu:\n{buf.decode('latin1', 'replace')[-1500:]}"
            )
        out = buf.decode("latin1", errors="replace")
        for expected in (
            "KN5800 processor",
            "DECsystem 5810 server",
            "xmi 0 at address 0x11800000",
            "kdm0 at xmi0 node 5",
            "uq24 at kdm0",
            "ra0 at uq24 slave 0",
            "ULTRIX V4.5",
        ):
            if expected not in out:
                raise AssertionError(f"[isis-ultrix-4.5] Expected {expected!r} in boot output:\n{out[-1500:]}")

        mark = len(buf)
        time.sleep(0.2)
        os.write(master, b"3\r")
        if not read_until(b"# ", 15.0, mark):
            raise AssertionError(
                f"[isis-ultrix-4.5] Timed out waiting for ULTRIX shell # :\n{buf[mark:].decode('latin1', 'replace')[-800:]}"
            )
        mark = len(buf)
        time.sleep(0.1)
        os.write(master, b"echo ISIS_OK; ls /vmunix\r")
        if not read_until(b"/vmunix", 10.0, mark):
            raise AssertionError(
                f"[isis-ultrix-4.5] Timed out waiting for shell output:\n{buf[mark:].decode('latin1', 'replace')[-800:]}"
            )
        print("[isis-ultrix-4.5] ULTRIX V4.5 boot + shell PASSED!")
    finally:
        close_proc(proc, master)


def main():
    install_watchdog(180.0, os.path.basename(__file__))
    tmp_fd, tmp_disk = tempfile.mkstemp(prefix="isis_kdm70_", suffix=".dsk")
    os.close(tmp_fd)
    with open(tmp_disk, "wb") as f:
        f.truncate(1024 * 1024)
    try:
        run_case("isis-1cpu-64m", "SET CPU 64M\nSET CPU 1CPU", "Node0=XMP Node4=XMA Node5=KDM70 Node6=XBI", tmp_disk)
        run_case("isis-4cpu-256m", "SET CPU 256M\nSET CPU 4CPU", "Node0=XMP Node1=XMP Node2=XMP Node3=XMP Node4=XMA Node5=KDM70 Node6=XBI", tmp_disk)
        run_ultrix_boot()
        print("All Isis (KN5800 DECsystem 5800) XMI/SMP/KDM70 + ULTRIX V4.5 checks PASSED!")
    finally:
        if os.path.exists(tmp_disk):
            os.unlink(tmp_disk)


if __name__ == "__main__":
    main()
