CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -MMD -MP
LDLIBS  += -lm -lpthread

SRC = src/main.c src/cpu.c src/cputime.c src/translate.c src/jit_x64.c src/mem.c src/util.c \
      src/os.c src/os_exec.c src/os_task.c src/os_icon.c src/os_dos.c src/os_misc.c src/hunk.c src/lvo_tables.c \
      src/gfx.c src/intuition.c src/font8x8.c src/audio.c src/iffparse.c src/dtformats.c src/lha.c \
      src/whd_slave.c src/whd_resload.c src/whd_files.c src/whd_patch.c src/whd_cpu.c src/whd_chips.c src/whd_display.c src/whd_paula.c src/whd_input.c src/whd_vfs.c src/whd_kick.c src/decrunch.c src/chip_custom.c \
      src/chip_host.c src/lowlevel.c src/whd_state.c src/whd_panel.c src/launcher.c src/unix_cpu.c src/unix_hw.c src/unix_disp.c

BUILD = build
EXE   = ami68x

ifeq ($(WIN),1)
# Windows build with mingw-w64 (make windows SDL2_WIN=.../SDL2-2.x/x86_64-w64-mingw32):
# one ami68x.exe, SDL2 linked in, POSIX calls mapped by src/win/compat.h
CC      = x86_64-w64-mingw32-gcc
BUILD   = build-win
EXE     = ami68x.exe
SRC    += src/win32.c src/display_sdl.c src/hd_scale.c src/gpu_d3d11.c
CFLAGS += -include src/win/compat.h -Isrc/win -DHAVE_SDL -DSDL_MAIN_HANDLED -I$(SDL2_WIN)/include -I$(SDL2_WIN)/include/SDL2
ifneq ($(PNG_WIN),)
# PNG pictures for the datatypes: zlib and libpng built for mingw, installed in PNG_WIN
CFLAGS += -DHAVE_PNG -I$(PNG_WIN)/include
PNG_LIBS_WIN = -L$(PNG_WIN)/lib -lpng16 -lz
endif
# a Windows program, with no console of its own (win32.c: win_init)
LDFLAGS += -mwindows
LDLIBS  = -static -L$(SDL2_WIN)/lib -lSDL2 $(PNG_LIBS_WIN) -lm -lpthread -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 \
          -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -lcomdlg32 -ldinput8
else
ifeq ($(shell uname -s),Darwin)
# macOS: ucontext needs _XOPEN_SOURCE (and _DARWIN_C_SOURCE for the rest);
# the x86-64 build also runs on Apple Silicon through Rosetta 2
CFLAGS += -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE -Wno-deprecated-declarations
endif
# Windows (intuition/graphics) need SDL2; without it ami68x still runs CLI programs.
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null)
endif
ifeq ($(WIN),1)
else ifneq ($(SDL_LIBS),)
SRC    += src/display_sdl.c src/hd_scale.c
CFLAGS += $(SDL_CFLAGS) -DHAVE_SDL
LDLIBS += $(SDL_LIBS)
else
SRC    += src/display_none.c
endif
PNG_LIBS := $(if $(filter 1,$(WIN)),,$(shell pkg-config --libs libpng 2>/dev/null))
ifneq ($(PNG_LIBS),)
CFLAGS += -DHAVE_PNG $(shell pkg-config --cflags libpng)
LDLIBS += $(PNG_LIBS)
endif
OBJ = $(SRC:src/%.c=$(BUILD)/%.o)
ifeq ($(WIN),1)
OBJ += $(BUILD)/ami68x_res.o
endif

all: $(EXE)

$(EXE): $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $(BUILD)

# the icon of ami68x.exe
$(BUILD)/ami68x_res.o: src/win/ami68x.rc dist/windows/ami68x.ico | $(BUILD)
	x86_64-w64-mingw32-windres $< -O coff -o $@

# ami68x.com: for the Command Prompt and PowerShell, which wait for it (src/win/ami68xcom.c)
ifeq ($(WIN),1)
all: ami68x.com
ami68x.com: src/win/ami68xcom.c $(BUILD)/ami68x_res.o
	$(CC) -O2 -s -Wall -Wextra -mconsole -o $@ $^
endif

# ami68x.exe for Windows: needs gcc-mingw-w64-x86-64 and SDL2's mingw package
# (SDL2-devel-2.x-mingw.tar.gz from github.com/libsdl-org/SDL/releases); PNG_WIN,
# optional, is a prefix with zlib and libpng built for mingw
windows:
	$(MAKE) WIN=1 SDL2_WIN=$(SDL2_WIN) PNG_WIN=$(PNG_WIN)

CORE = src/cpu.c src/cputime.c src/mem.c src/translate.c src/jit_x64.c src/util.c

tests/cputest: tests/cputest.c $(CORE) src/cpu.h src/fpu.inc
	$(CC) $(CFLAGS) -o $@ tests/cputest.c $(CORE) $(LDLIBS)

tests/jittest: tests/jittest.c $(CORE) src/cpu.h src/fpu.inc
	$(CC) $(CFLAGS) -o $@ tests/jittest.c $(CORE) $(LDLIBS)

tests/lhatest: tests/lhatest.c src/lha.c src/lha.h
	$(CC) $(CFLAGS) -Isrc -o $@ tests/lhatest.c src/lha.c

# Amiga test programs (needs gcc-m68k-linux-gnu and: pip install pyelftools)
test-programs:
	tests/build_all.sh

# Run the self-checking Amiga programs with the JIT and with the interpreter
check: ami68x tests/lhatest
	tests/run_lha.sh
	tests/run_whd.sh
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
	rm -rf build build-win ami68x ami68x.exe ami68x.com tests/cputest tests/jittest tests/lhatest

-include $(OBJ:.o=.d)

.PHONY: all clean lvo check difftest test-programs windows
