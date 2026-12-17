#!/usr/bin/env python3
"""WHDLoad's QA suite (Src/qa of the official DEV package) under ami68x --whdload.

The expected result of every check is the one in qa.asm, read the way the
suite's own qa.pl reads it: a line
    TAB <number>,<label> ;<REASON>[,<pattern>...] ;<WHDLoad options> ;<comment>
(TAB: QA.Slave, TDC: QADC.Slave). The check runs as
    ami68x --whdload <slave> NoReq Custom1=<number> <options>
and passes when the exit code is the reason's (0 = OK, 100 + TDREASON_x)
and every pattern is in the output.

Checks numbered 10000 and above need a 68030-68060 MMU, as in qa.pl; the
ones that need the 'd' protection bit are not run where the filesystem
cannot keep it (NOT_YET, with the reason printed). The package's files are copied to a temporary directory
first: the checks write files.

usage: whdqa.py <ami68x> <qa directory> [number...]
"""
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile

NOT_YET = {}
def later(nums, why):
    for n in nums:
        NOT_YET[n] = why

D_BIT = [5710, 5711, 5720, 5721, 5722, 5723, 5724, 5725, 5726]   # need data/protected_delete without 'd'

def protect_d(path):
    """qa.pl's 'protect data/protected_delete d sub': ami68x keeps the 'd'
    bit in the extended attribute user.amiga.protection (fib_Protection in
    eight hex digits, bit 0 set: not deletable). False if the filesystem or
    the platform cannot keep it."""
    try:
        os.setxattr(path, "user.amiga.protection", b"00000001")
        return True
    except (AttributeError, OSError):
        pass
    if sys.platform == "darwin":
        r = subprocess.run(["xattr", "-w", "user.amiga.protection", "00000001", path],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return r.returncode == 0
    return False

REASONS = {}

def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    ami, qa = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    only = set(int(a) for a in sys.argv[3:])
    with open(os.path.join(qa, "tdreason.i")) as f:
        for line in f:
            m = re.match(r"^TDREASON_(\w+)=(-?\d+)", line)
            if m:
                REASONS[m.group(1)] = int(m.group(2))
    work = tempfile.mkdtemp(prefix="ami68x-whdqa-")
    try:
        return run(ami, qa, work, only)
    finally:
        for root, dirs, files in os.walk(work):
            for n in dirs + files:
                try:
                    os.chmod(os.path.join(root, n), 0o755)
                except OSError:
                    pass
        shutil.rmtree(work, ignore_errors=True)

def run(ami, qa, work, only):
    for n in ("QA.Slave", "QADC.Slave"):
        shutil.copy(os.path.join(qa, n), work)
    shutil.copytree(os.path.join(qa, "data"), os.path.join(work, "data"))
    for n in ("data.lha", "data.zip"):                                  # Data= as an archive (VFS)
        shutil.copy(os.path.join(qa, n), work)
    os.makedirs(os.path.join(work, "data", "dir"), exist_ok=True)       # an empty directory, as in data.lha
    pw = os.path.join(work, "data", "protected_write")                  # qa.pl: protect ... w sub
    os.chmod(pw, os.stat(pw).st_mode & ~(stat.S_IWUSR | stat.S_IWGRP | stat.S_IWOTH))
    if not protect_d(os.path.join(work, "data", "protected_delete")):   # qa.pl: protect ... d sub
        later(D_BIT, "the 'd' protection bit: no extended attributes on this filesystem")
    tmp = os.path.join(work, "tmp")
    os.makedirs(tmp)
    env = dict(os.environ, TMPDIR=tmp, AMI68X_LANG="en")
    env.pop("AMI68X_WHDTRACE", None)

    slave = {"TAB": "QA.Slave", "TDC": "QADC.Slave"}
    ok = fail = skipped = 0
    failures = []
    with open(os.path.join(qa, "qa.asm"), encoding="latin-1") as f:
        lines = f.readlines()
    for line in lines:
        m = re.match(r"^\s+(TAB|TDC)\s+(\d+),[\w\s]*;(.*?)[\s\r\n]*$", line)
        if not m:
            continue
        typ, num, rest = m.group(1), int(m.group(2)), m.group(3)
        if num >= 10000 or (only and num not in only):
            continue
        rest = re.sub(r"\s*;\s*", ";", rest)
        parts = rest.split(";")
        rsn, arg = parts[0], parts[1] if len(parts) > 1 else ""
        pats = rsn.split(",")
        rsn, pats = pats[0], pats[1:]
        if num in NOT_YET:
            skipped += 1
            continue
        m2 = re.search(r"SavePath=(\S+)", arg)
        if m2:                                    # qa.pl deletes SavePath/SaveDir first
            d = re.search(r"SaveDir=(\S+)", arg)
            if d:
                shutil.rmtree(os.path.join(tmp, "ami68x-whd-T-%d" % os.getuid(), d.group(1)), ignore_errors=True)
        cmd = [ami, "--whdload", slave[typ], "NoReq", "Custom1=%d" % num] + arg.split()
        try:
            p = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
            out, rc = p.stdout.decode("latin-1"), p.returncode
        except subprocess.TimeoutExpired:
            out, rc = "(timeout)", -1
        got = -1 if rc == 0 else rc - 100
        want = REASONS.get(rsn)
        name = next((k for k, v in REASONS.items() if v == got), "exit code %d" % rc)
        miss = [pt for pt in pats if pt not in out]
        if got == want and not miss and 0 <= rc <= 255 and (rc == 0 or rc > 100):
            ok += 1
        else:
            fail += 1
            why = "expected %s got %s" % (rsn, name) if got != want else "pattern '%s' not in the output" % miss[0]
            failures.append("%d %s %s: %s\n    %s" % (num, typ, arg, why, out.strip().replace("\n", "\n    ")))
    for f in failures:
        print("FAIL: whd QA " + f)
    if only:
        print("whd QA: %d ok, %d failed" % (ok, fail))
    else:
        if skipped:
            print("whd QA: %d ok, %d failed, %d not run (%s)"
                  % (ok, fail, skipped, "; ".join(sorted(set(NOT_YET.values())))))
        else:
            print("whd QA: %d ok, %d failed" % (ok, fail))
    return 1 if fail else 0

if __name__ == "__main__":
    sys.exit(main())
