#!/bin/sh
# Build the Intuition test programs with vbcc (running under ami68x) and the
# official NDK headers, then run them headless with scripted input.
# Needs, extracted under tests/aminet/: vbcc_bin_amigaos68k, vbcc_target_m68k-amiga
# and NDK3.2 (all from Aminet).
cd "$(dirname "$0")/.."
A=$PWD/ami68x
V=$PWD/tests/aminet/vbcc_bin_amigaos68k/vbcc_bin_amigaos68k
T=$PWD/tests/aminet/vbcc_target_m68k-amiga/vbcc_target_m68k-amigaos/targets/m68k-amigaos
N=$PWD/tests/aminet/NDK3.2/Include_H
for d in "$V" "$T" "$N"; do
    [ -d "$d" ] || { echo "skip: $d missing (see tests/run_gui.sh)"; exit 0; }
done
W=$(mktemp -d)
cp tests/vbcc/finestra.c tests/vbcc/schermo.c tests/vbcc/menu.c "$W"/
cd "$W" || exit 1
for p in finestra schermo menu; do
    "$A" -A vbcc="$V" -A vincludeos3="$T/include" -A vlibos3="$T/lib" -A NDK="$N" \
        "$V/bin/vc" -c99 -Ivincludeos3: -INDK: $p.c -o $p >/dev/null 2>&1 || { echo "FAIL: vc $p"; exit 1; }
done
status=0
check() {   # program, expected output line, events
    out=$(SDL_VIDEODRIVER=dummy AMI68X_REQUEST=0 AMI68X_EVENTS="$3" timeout 30 "$A" "$1" 2>/dev/null)
    if echo "$out" | grep -qF "$2"; then echo "ok    $1: $2"; else echo "FAIL  $1: expected \"$2\""; echo "$out"; status=1; fi
}
EV1="300:click:60:125;500:key:x;700:click:45:146;900:click:45:146;1100:close"
check finestra "clic in 60,125" "$EV1"
check finestra "tasto 'x'" "$EV1"
check finestra "bottone premuto (2)" "$EV1"
check finestra "fine" "$EV1"
EV2="1800:click:141:222;1900:key:bs;2000:key:O;2100:key:K;2200:key:return;2400:click:200:150"
check schermo "animazione finita" "$EV2"
check schermo "testo inserito: \"OKscrivi qui\"" "$EV2"
check schermo "fine" "$EV2"
EV3="300:rdown:20:5;350:move:20:15;400:rup:20:15;600:amiga:o;800:rdown:100:5;850:move:100:40;900:move:170:50;1000:rup:170:50;1200:rdown:100:5;1250:move:100:52;1300:rup:100:52;1500:rdown:100:5;1550:move:100:25;1600:rup:100:25;1800:amiga:q"
check menu "menu 0 voce 0 sub 31: Nuovo" "$EV3"
check menu "menu 0 voce 1 sub 31: Apri" "$EV3"
check menu "menu 1 voce 3 sub 1: Lento [spuntato]" "$EV3"
check menu "menu 1 voce 4 sub 31: Griglia [spuntato]" "$EV3"
check menu "nessuna voce" "$EV3"
check menu "menu 0 voce 3 sub 31: Esci" "$EV3"
rm -rf "$W"
exit $status
