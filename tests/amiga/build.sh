#!/bin/sh
# Build an Amiga hunk executable from C with the Debian/Ubuntu m68k cross
# compiler:  build.sh <name> [cpu flags]   e.g. build.sh hello -m68000
set -e
cd "$(dirname "$0")"
name=$1; shift
cpu=${*:--m68000}
mkdir -p ../bin
m68k-linux-gnu-gcc $cpu -O2 -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-asynchronous-unwind-tables \
    -Wall -Wno-unused-function -c -o /tmp/ami68x-$name.o $name.c
m68k-linux-gnu-gcc $cpu -c -o /tmp/ami68x-crt0.o crt0.S
m68k-linux-gnu-ld -T amiga.ld --emit-relocs -nostdlib -o /tmp/ami68x-$name.elf \
    /tmp/ami68x-crt0.o /tmp/ami68x-$name.o $(m68k-linux-gnu-gcc $cpu -print-libgcc-file-name)
python3 ../../tools/elf2hunk.py /tmp/ami68x-$name.elf ../bin/$name
