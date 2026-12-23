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
# the Unix mode's processor: a kernel of ours, an ELF file linked at 0
${CROSS:-m68k-linux-gnu-}gcc -m68030 -m68881 -nostdlib -static -Wl,-Ttext=0,--build-id=none,-z,norelro,-z,noseparate-code \
    -o "$(dirname "$0")/bin/mmu.elf" "$(dirname "$0")/unix/mmu.S"
