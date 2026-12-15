CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -MMD -MP
LDLIBS  += -lm

SRC = src/main.c src/cpu.c src/translate.c src/jit_x64.c src/mem.c src/util.c \
      src/os.c src/os_exec.c src/os_dos.c src/os_misc.c src/hunk.c src/lvo_tables.c
OBJ = $(SRC:src/%.c=build/%.o)

all: ami68x

ami68x: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

tests/cputest: tests/cputest.c src/cpu.c src/mem.c src/translate.c src/util.c src/cpu.h src/fpu.inc
	$(CC) $(CFLAGS) -o $@ tests/cputest.c src/cpu.c src/mem.c src/translate.c src/util.c $(LDLIBS)

# Regenerate the library jump-table descriptions (needs: pip install amitools)
lvo:
	python3 tools/gen_lvo.py > src/lvo_tables.c

clean:
	rm -rf build ami68x tests/cputest

-include $(OBJ:.o=.d)

.PHONY: all clean lvo
