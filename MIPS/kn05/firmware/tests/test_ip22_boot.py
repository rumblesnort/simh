#!/usr/bin/env python3
# test_ip22_boot.py: SGI Indy / Indigo2 / Challenge S (IP22 / IP24) regression test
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
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_timeout import install_watchdog, popen_tracked, safe_close_proc

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../../.."))
SIMH = os.path.join(ROOT, "BIN/ip22")
ROM = os.path.join(ROOT, "MIPS/kn05/firmware/build/ip22_arcs.bin")
ISO = os.path.abspath(os.path.join(ROOT, "../simh-images/netbsd/sgimips/NetBSD-11.1-sgimips.iso"))

MODELS = [
    "INDY-R4400", "INDY-R4600", "INDY-R5000", "INDY-R4000",
    "INDIGO2-R4400", "INDIGO2-R4000",
    "CHALLENGES-R4400", "CHALLENGES-R4600", "CHALLENGES-R5000",
]


def test_models():
    for m in MODELS:
        p = subprocess.run([SIMH], input=f"set cpu {m}\nshow cpu\nq\n".encode(),
                           capture_output=True, timeout=5)
        out = p.stdout.decode("latin1", "replace")
        assert f"model={m}" in out, f"Model {m} missing in SHOW CPU:\n{out}"
    print(f"[PASS] All {len(MODELS)} IP22/IP24 SET CPU models verified")


def test_arcs_and_ip2xboot():
    if not os.path.exists(ISO):
        print(f"[SKIP] {ISO} not found")
        return
    master, slave = pty.openpty()
    proc = popen_tracked([SIMH], stdin=slave, stdout=slave, stderr=slave, close_fds=True)
    os.close(slave)
    buf = b""
    t0 = time.time()
    sent_ini = False
    sent_hinv = False
    sent_boot = False
    try:
        while time.time() - t0 < 15:
            r, _, _ = select.select([master], [], [], 0.2)
            if master in r:
                try:
                    data = os.read(master, 4096)
                except OSError:
                    break
                if not data:
                    break
                buf += data
                s = buf.decode("latin1", "replace")
                if not sent_ini and "sim>" in s:
                    ini = (f"set cpu INDY-R4400\nset cpu 64m\nload -r {ROM}\n"
                           f"attach rz4 {ISO}\ngo\n")
                    os.write(master, ini.encode())
                    sent_ini = True
                if sent_ini and not sent_hinv and ">> " in s:
                    os.write(master, b"hinv\r")
                    sent_hinv = True
                if sent_hinv and not sent_boot and "Memory size: 64 Mbytes" in s:
                    os.write(master, b"boot\r")
                    sent_boot = True
                if "NetBSD/sgimips 11.1 Bootstrap" in s and "devopen:" in s:
                    break
    finally:
        safe_close_proc(proc, master)
    out = buf.decode("latin1", "replace")
    assert "SGI IP22/IP24 Clean-Room ARCS PROM" in out, f"ARCS banner missing:\n{out}"
    assert "NetBSD/sgimips 11.1 Bootstrap" in out, f"ip2xboot banner missing:\n{out}"
    print("[PASS] IP22 ARCS PROM + NetBSD/sgimips 11.1 Bootstrap (ip2xboot) verified")


def test_ng1_device():
    master, slave = pty.openpty()
    proc = popen_tracked([SIMH], stdin=slave, stdout=slave, stderr=slave, close_fds=True)
    os.close(slave)
    buf = b""
    t0 = time.time()
    sent_ini = False
    sent_hinv = False
    try:
        while time.time() - t0 < 15:
            r, _, _ = select.select([master], [], [], 0.2)
            if master in r:
                try:
                    data = os.read(master, 4096)
                except OSError:
                    break
                if not data:
                    break
                buf += data
                s = buf.decode("latin1", "replace")
                if not sent_ini and "sim>" in s:
                    ini = (f"set cpu INDY-R4400\nset cpu 64m\nset ng1 enable\n"
                           f"set ng1 headless\nshow ng1\nload -r {ROM}\ngo\n")
                    os.write(master, ini.encode())
                    sent_ini = True
                if sent_ini and not sent_hinv and ">> " in s:
                    os.write(master, b"hinv\r")
                    sent_hinv = True
                if sent_hinv and "Memory size: 64 Mbytes" in s:
                    break
    finally:
        safe_close_proc(proc, master)
    out = buf.decode("latin1", "replace")
    assert "NG1" in out and "HEADLESS" in out, f"SHOW NG1 missing:\n{out}"
    assert "SGI IP22/IP24 Clean-Room ARCS PROM" in out, f"ARCS banner missing:\n{out}"
    print("[PASS] IP22 NG1 device (SET NG1 ENABLE/HEADLESS + ARCS hinv) verified")


def main():
    install_watchdog(120.0, os.path.basename(__file__))
    test_models()
    test_ng1_device()
    test_arcs_and_ip2xboot()
    print("All SGI IP22/IP24 checks PASSED!")


if __name__ == "__main__":
    main()
