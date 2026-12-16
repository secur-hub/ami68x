#!/bin/sh
# The LhA reader (src/lha.c, for icon sets from Aminet): archives written by
# tools/gen_lha.py with every method (-lh0-, -lh5-, -lh6-, -lh7-) and header
# level (0, 1, 2), read back and compared; damaged members refused (CRC).
cd "$(dirname "$0")/.."
command -v python3 >/dev/null || { echo "skip: lha (no python3)"; exit 0; }
[ -x tests/lhatest ] || { echo "FAIL: tests/lhatest not built"; exit 1; }
R=$PWD
W=$(mktemp -d)
cd "$W" || exit 1
python3 - <<'EOF'
import random
random.seed(1)
w = ["amiga", "icona", "tema", "workbench", "cassetto", "disco", "\n"]
open("testo.txt", "w").write(" ".join(random.choice(w) for _ in range(30000)))
open("rnd.bin", "wb").write(bytes(random.getrandbits(8) for _ in range(5000)))
open("uno.txt", "w").write("a" * 300)
open("vuoto.txt", "w").write("")
open("piccolo.txt", "w").write("ciao")
EOF
status=0
for m in lh0 lh5 lh6 lh7; do
    for l in 0 1 2; do
        mkdir -p "$m$l/sotto"
        cp testo.txt rnd.bin uno.txt vuoto.txt "$m$l/"; cp piccolo.txt "$m$l/sotto/"
        python3 "$R/tools/gen_lha.py" prova.lha --append --method $m --level $l \
            $m$l/testo.txt $m$l/rnd.bin $m$l/uno.txt $m$l/vuoto.txt $m$l/sotto/piccolo.txt || status=1
    done
done
out=$("$R/tests/lhatest" prova.lha .) || status=1
echo "$out" | grep -q "^60 members, 0 failed" && echo "ok    lha: $out" || { echo "FAIL  lha: $out"; status=1; }
out=$("$R/tests/lhatest" -bad prova.lha) || status=1
echo "$out" | grep -q " 0 came out" && echo "ok    lha: $out" || { echo "FAIL  lha: $out"; status=1; }
# ami68x -X: the same archive extracted to a directory; and two archives after
# some code, as in an Aminet .run (lha.run), both found
if [ -x "$R/ami68x" ]; then
    "$R/ami68x" -X prova.lha estratto >/dev/null || status=1
    if diff -r lh51 estratto/lh51 >/dev/null && diff -r lh72 estratto/lh72 >/dev/null; then echo "ok    lha: -X estrae 60 file"
    else echo "FAIL  lha: -X"; status=1; fi
    python3 "$R/tools/gen_lha.py" a.lha --method lh5 --level 0 uno.txt >/dev/null
    python3 "$R/tools/gen_lha.py" b.lha --method lh6 --level 1 testo.txt >/dev/null
    python3 -c "import sys; open('auto.run','wb').write(b'\0\0\x03\xf3' + bytes(3000) + open('a.lha','rb').read() + bytes(64) + open('b.lha','rb').read())"
    "$R/ami68x" -X auto.run run >/dev/null || status=1
    if cmp -s uno.txt run/uno.txt && cmp -s testo.txt run/testo.txt; then echo "ok    lha: -X di un .run con due archivi"
    else echo "FAIL  lha: -X di un .run"; status=1; fi
fi
cd "$R" && rm -rf "$W"
exit $status
