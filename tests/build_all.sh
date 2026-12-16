#!/bin/sh
# Build every test program as an Amiga hunk executable.
set -e
B="$(dirname "$0")/amiga/build.sh"
"$B" hello -m68000
"$B" exitcode -m68000
"$B" selftest -m68000
"$B" selftest020 -m68020
"$B" fputest -m68020 -m68881 -ffast-math
"$B" chiptest -m68000
"$B" bench -m68000
"$B" bench020 -m68020
"$B" benchflow -m68000
"$B" benchflow020 -m68020
