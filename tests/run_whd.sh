#!/bin/sh
# WHDLoad Slaves (src/whd_slave.c), through ami68x --whdinfo:
#  1. Slaves built here (tests/whdslaves.py): valid ones of every structure
#     version, and malformed ones that must be refused with the right reason;
#  2. the Slaves of WHDLoad's official DEV package (whdload.de), when it can
#     be downloaded and its SHA-256 is the one checked here (the package keeps
#     its name across versions: a newer one is skipped, not failed).
cd "$(dirname "$0")/.."
command -v python3 >/dev/null || { echo "skip: whd (no python3)"; exit 0; }
[ -x ./ami68x ] || { echo "FAIL: ami68x not built"; exit 1; }
status=0
python3 -I tests/whdslaves.py "$PWD/ami68x" || status=1

DEV_URL=https://whdload.de/whdload/WHDLoad_dev.lha
DEV_SHA=f43ca6e5abc228f37d561d3772aa0fa791e900a90a39a0e87b3f78711448d1f4
D=tests/aminet/whdload
mkdir -p "$D"
if [ ! -f "$D/WHDLoad_dev.lha" ]; then
    curl -fsSL -m 120 -o "$D/WHDLoad_dev.lha.part" "$DEV_URL" 2>/dev/null && mv "$D/WHDLoad_dev.lha.part" "$D/WHDLoad_dev.lha"
fi
sha=$( (sha256sum "$D/WHDLoad_dev.lha" 2>/dev/null || shasum -a 256 "$D/WHDLoad_dev.lha" 2>/dev/null) | cut -d' ' -f1)
if [ "$sha" != "$DEV_SHA" ]; then
    echo "skip: whd DEV package (not downloaded, or a newer one: SHA-256 ${sha:-none})"
else
    [ -d "$D/dev/WHDLoad" ] || ./ami68x -X "$D/WHDLoad_dev.lha" "$D/dev" >/dev/null || { echo "FAIL: whd DEV package not extracted"; status=1; }
    S=$D/dev/WHDLoad/Src
    for t in "qa/QA.Slave|Quality Assurance Slave|BaseMem       \$40000|ExpMem        \$10000 (64 KB), required" \
             "qa/QADC.Slave|Quality Assurance Slave - DC|ws_Flags      \$2002 (NoError Examine)" \
             "slave-examples/readjoyport.slave|Test ReadJoyPort Slave|keyexit       \$59 (F10)"; do
        f=${t%%|*}; rest=${t#*|}
        out=$(AMI68X_LANG=en ./ami68x --whdinfo "$S/$f" 2>&1); rc=$?
        ok=1; [ $rc = 0 ] || ok=0
        IFS='|'; for want in $rest; do case "$out" in *"$want"*) ;; *) ok=0 ;; esac; done; unset IFS
        if [ $ok = 1 ]; then echo "ok   whd DEV $f"; else echo "FAIL whd DEV $f (exit $rc)"; echo "$out"; status=1; fi
    done
fi
exit $status
