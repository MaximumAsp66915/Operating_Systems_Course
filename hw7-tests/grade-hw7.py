#!/usr/bin/env python3
# grade-hw7.py — automatic grader for hw7 (sleep/wakeup, semaphores, barriers).
#
# Usage: run from the xv6 root directory (the directory that contains the
# Makefile):
#
#     python3 hw7-tests/grade-hw7.py
#
# The script installs kernel/hw7.h and six test programs into the xv6 tree,
# adds the programs to UPROGS if needed, builds xv6, boots it in QEMU with a
# single CPU and runs the tests.  Each program covers one graded section:
#
#   t_sem       counting-semaphore API, blocking and post-before-wait
#   t_mutex     mutual exclusion over homework 5 shared memory
#   t_prodcons  bounded producer/consumer with empty/full/mutex
#   t_fair      FIFO handoff, killed waiters and IPC_RMID
#   t_barrier   reusable barrier and broken-round recovery
#   t_regress   homework 5 and 6 features still work
#
# Homework 7 continues on top of the homework 6 kernel: kernel/hw6.h,
# kernel/hw5.h, the copy-on-write fork and the homework 5 system calls must
# still be present.
#
# Exit code: 0 = 6/6, 1 = some check failed, 2 = build/environment error.

import os
import re
import shutil
import subprocess
import sys
import time

sys.stdout.reconfigure(line_buffering=True)

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TESTS = ["t_sem", "t_mutex", "t_prodcons", "t_fair", "t_barrier", "t_regress"]
HEADERS = ["hw7.h"]


def die(msg, code=2):
    print(f"grade-hw7: {msg}")
    sys.exit(code)


# --------------------------------------------------------------- install --

def install_tests():
    mkpath = os.path.join(ROOT, "Makefile")
    if not os.path.exists(mkpath):
        die("Makefile not found — run this script from the xv6 directory "
            "(python3 hw7-tests/grade-hw7.py)")

    for prev in ("hw5.h", "hw6.h"):
        if not os.path.exists(os.path.join(ROOT, "kernel", prev)):
            die(f"kernel/{prev} not found — homework 7 must be done on top "
                "of the homework 6 kernel")

    # The shared ABI header must match the one the tests use.
    for h in HEADERS:
        src = os.path.join(HERE, h)
        if not os.path.exists(src):
            die(f"missing {h} next to grade-hw7.py")
        shutil.copy(src, os.path.join(ROOT, "kernel", h))

    for t in TESTS:
        src = os.path.join(HERE, t + ".c")
        if not os.path.exists(src):
            die(f"missing {t}.c next to grade-hw7.py")
        shutil.copy(src, os.path.join(ROOT, "user", t + ".c"))

    with open(mkpath) as f:
        lines = f.read().split("\n")

    missing = [t for t in TESTS if not any("$U/_" + t in l for l in lines)]
    if missing:
        # Locate the UPROGS block: from "UPROGS=" up to the next
        # non-indented line (the next make rule, e.g. "fs.img:").
        i = next((i for i, l in enumerate(lines) if l.startswith("UPROGS=")),
                 None)
        if i is None:
            die("cannot find UPROGS= in Makefile")
        r = i + 1
        while r < len(lines) and (not lines[r] or lines[r][0].isspace()):
            r += 1
        block = [l for l in lines[i:r] if l.rstrip() != "\\"]
        entries = [k for k, l in enumerate(block)
                   if l.lstrip().startswith("$U/")]
        if not entries:
            die("cannot find UPROGS entries in Makefile")
        last = entries[-1]
        # Normalize every entry to end with exactly one backslash, so
        # the new lines can be appended after the last real entry.
        for k in entries:
            block[k] = block[k].rstrip().rstrip("\\").rstrip() + "\\"
        for k, t in enumerate(missing):
            entry = "\t$U/_" + t
            if k != len(missing) - 1:
                entry += "\\"
            block.insert(last + 1 + k, entry)
        lines[i:r] = block
        with open(mkpath, "w") as f:
            f.write("\n".join(lines))
        print(f"grade-hw7: added {', '.join(missing)} to Makefile UPROGS")


# ----------------------------------------------------------------- build --

def build():
    print("grade-hw7: building xv6 ...")
    r = subprocess.run(["make", "kernel/kernel", "fs.img"], cwd=ROOT,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True)
    if r.returncode != 0:
        print(r.stdout[-5000:])
        die("build failed — fix compile errors first", 2)


# ------------------------------------------------------------------ QEMU --

class Qemu:
    def __init__(self):
        # A single CPU keeps the scheduling order of the FIFO, mutex and
        # barrier tests deterministic.
        self.proc = subprocess.Popen(["make", "qemu", "CPUS=1"], cwd=ROOT,
                                     stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT)
        os.set_blocking(self.proc.stdout.fileno(), False)
        self.out = bytearray()

    def drain(self, secs=0.3):
        end = time.time() + secs
        while time.time() < end:
            try:
                b = os.read(self.proc.stdout.fileno(), 4096)
                if b:
                    self.out.extend(b)
                else:
                    time.sleep(0.05)
            except (BlockingIOError, ValueError):
                time.sleep(0.05)

    def waitfor(self, pat, timeout):
        end = time.time() + timeout
        while time.time() < end:
            self.drain(0.3)
            if re.search(pat, self.text()):
                return True
        return False

    def send(self, cmd):
        self.proc.stdin.write(cmd.encode())
        self.proc.stdin.flush()

    def text(self):
        return self.out.decode("utf-8", "replace")

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(5)
        except subprocess.TimeoutExpired:
            self.proc.kill()


def run_test(q, name, timeout):
    """Run one test program; return (ok, reason).

    A test may deliberately get a child killed (a waiter or a barrier party),
    so a usertrap message in the output is not by itself a failure.  The
    verdict comes from the program's own OK/FAILED line; if the shell prompt
    comes back first, the test process died.
    """
    q.out = bytearray()  # only look at this command's output
    q.send(name + "\n")
    pat = rf"(?m){name}: (OK|FAILED)|panic|^\$ $"
    if not q.waitfor(pat, timeout):
        text = q.text()
        if re.search(r"exec .* failed|not found", text):
            return False, "program missing (not in UPROGS?)"
        return False, "timed out"
    q.drain(0.5)  # let the rest of the line arrive
    text = q.text()
    if f"{name}: OK" in text:
        return True, ""
    m = re.search(rf"{name}: FAILED: (.*)", text)
    if m:
        return False, m.group(1).strip()
    if "panic" in text:
        return False, "kernel panic:\n" + text[-1500:]
    return False, "the test process died (killed or trapped):\n" + text[-1200:]


# ------------------------------------------------------------------ main --

CHECKS = [
    ("t_sem", "counting semaphores", 90),
    ("t_mutex", "mutual exclusion", 120),
    ("t_prodcons", "bounded producer/consumer", 120),
    ("t_fair", "FIFO handoff and cleanup", 120),
    ("t_barrier", "reusable barrier", 120),
    ("t_regress", "homework 5 + 6 regression", 120),
]


def main():
    install_tests()
    build()

    results = []
    q = Qemu()
    try:
        if not q.waitfor(r"\$ ", 90):
            die("xv6 did not reach the shell prompt", 2)
        print("grade-hw7: xv6 booted, running tests ...\n")
        for idx, (name, label, timeout) in enumerate(CHECKS):
            ok, reason = run_test(q, name, timeout)
            results.append((name, label, ok, reason))
            if reason == "timed out":
                # The shell did not come back: the kernel is wedged, so
                # running the remaining tests would only burn more time.
                for n2, l2, _ in CHECKS[idx + 1:]:
                    results.append((n2, l2, False,
                                    "not run (the kernel stopped responding)"))
                break
            q.waitfor(r"\$ ", 5)  # let the shell prompt return
    finally:
        q.stop()

    print()
    score = 0
    for name, label, ok, reason in results:
        if ok:
            score += 1
            print(f"[OK]   {name:<12} ({label})")
        else:
            print(f"[FAIL] {name:<12} ({label})  {reason}")
    print(f"\nscore: {score}/6")
    sys.exit(0 if score == 6 else 1)


if __name__ == "__main__":
    main()
