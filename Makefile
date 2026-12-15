CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -MMD -MP
LDLIBS  += -lm -lpthread

SRC = src/main.c src/cpu.c src/translate.c src/jit_x64.c src/mem.c src/util.c \
      src/os.c src/os_exec.c src/os_task.c src/os_icon.c src/os_dos.c src/os_misc.c src/hunk.c src/lvo_tables.c \
      src/gfx.c src/intuition.c src/font8x8.c src/audio.c src/iffparse.c src/dtformats.c

# Windows (intuition/graphics) need SDL2; without it ami68x still runs CLI programs.
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null)
ifneq ($(SDL_LIBS),)
SRC    += src/display_sdl.c
CFLAGS += $(SDL_CFLAGS) -DHAVE_SDL
LDLIBS += $(SDL_LIBS)
else
SRC    += src/display_none.c
endif
PNG_LIBS := $(shell pkg-config --libs libpng 2>/dev/null)
ifneq ($(PNG_LIBS),)
CFLAGS += -DHAVE_PNG $(shell pkg-config --cflags libpng)
LDLIBS += $(PNG_LIBS)
endif
OBJ = $(SRC:src/%.c=build/%.o)

all: ami68x

ami68x: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

CORE = src/cpu.c src/mem.c src/translate.c src/jit_x64.c src/util.c

tests/cputest: tests/cputest.c $(CORE) src/cpu.h src/fpu.inc
	$(CC) $(CFLAGS) -o $@ tests/cputest.c $(CORE) $(LDLIBS)

tests/jittest: tests/jittest.c $(CORE) src/cpu.h src/fpu.inc
	$(CC) $(CFLAGS) -o $@ tests/jittest.c $(CORE) $(LDLIBS)

# Amiga test programs (needs gcc-m68k-linux-gnu and: pip install pyelftools)
test-programs:
	tests/build_all.sh

# Run the self-checking Amiga programs with the JIT and with the interpreter
check: ami68x
	tests/run_all.sh
	tests/run_all.sh -i

# CPU core vs Musashi (pip install machine68k), JIT vs interpreter
difftest: tests/cputest tests/jittest
	python3 tests/difftest.py 20000
	tests/jittest 100000
	JITTEST_LOOP=1 tests/jittest 40000

# Regenerate the library jump-table descriptions (needs: pip install amitools)
lvo:
	python3 tools/gen_lvo.py > src/lvo_tables.c

clean:
	rm -rf build ami68x tests/cputest tests/jittest

-include $(OBJ:.o=.d)

.PHONY: all clean lvo check difftest test-programs
