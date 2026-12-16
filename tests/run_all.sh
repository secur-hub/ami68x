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
exit $status
