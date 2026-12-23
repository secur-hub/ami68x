#!/bin/sh
# Run the self-checking Amiga programs; exits non-zero on any failure.
# Extra arguments are passed to ami68x (e.g. -i for the interpreter only).
cd "$(dirname "$0")/.."
status=0
for t in selftest selftest020 fputest chiptest; do
    out=$(./ami68x "$@" tests/bin/$t 2>&1) || status=1
    printf '%-12s %s\n' "$t" "$(echo "$out" | tail -1)"
done
for b in bench bench020 benchflow benchflow020; do
    printf '%-12s %s\n' "$b" "$(./ami68x "$@" tests/bin/$b | tr '\n' ' ')"
done
# the Unix mode (--netbsd): its processor and MMU, with tests/unix/mmu.S
if [ $# = 0 ]; then
    out=$(AMI68X_UNIXONCE=1 AMI68X_UNIXFAST=1 AMI68X_UNIXSECS=20 timeout 60 ./ami68x --netbsd tests/bin/mmu.elf -m 16 </dev/null 2>&1)
    echo "$out" | grep -v '^ok'
    { echo "$out" | grep -q '^end' && ! echo "$out" | grep -q FAIL; } || status=1
    printf '%-12s %s\n' mmu "$(echo "$out" | grep -c '^ok') ok, $(echo "$out" | grep -c FAIL) FAIL"
fi
exit $status
