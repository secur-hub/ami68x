# State of the work on ami68x

[Italiano](STATO_DEI_LAVORI.md)

This document hands the project over to a new working session (another
person or another assistant) that gets **only Git access**. It gathers the
rules, the method, the history and the pending work, as the project's owner
would explain them in person. Read all of it before touching anything.

Last update: 23 December 2026, with the resolution, the state slots,
MagicMenu and the Ultra filter (§7.3, §7.19, §7.20, §7.22). Every version up
to v0.2.39 is published: the next fixes go into v0.2.40.

**Two sessions work in parallel: read §11 before starting.**

---

## 1. Who the user is and how to work with them

- The owner writes **in Italian**, often from an iPhone: short messages,
  sometimes with typos, photos or videos of the screen. Always answer **in
  Italian**, clearly and without needless jargon.
- They use **Windows 11** (an Acer Aspire laptop, not very fast), have
  WinRAR, and their user folder is `C:\Users\ffara`. They try the WHDLoad
  games and the Workbench with the Release zips.
- They report bugs with sentences like "the character is invisible", "the
  music slows down", "the right button doesn't work". The method is always:
  reproduce the problem, find the real cause (with measurements and traces),
  make a **general** fix (one that holds for every game doing the same thing,
  not a trick for one game), verify, write tests where possible, update the
  documentation and release notes, commit and push, give the link to publish
  the release.
- Always say honestly what you verified and what you did not (for example
  "the Windows version is built but I haven't tried it").
- A recurring question: "do the improvements for one game also hold for the
  others?". The answer must be able to be yes: fixes go into the hardware
  emulation, not into special cases. Per-game exceptions live only in the
  known games list (see §8.6).

## 2. Rules that are not up for discussion

### 2.1 Commit author

- Every commit is made like this (name and address chosen by the owner for
  the project):

  ```
  git -c user.name="Fabrizio Faraone" -c user.email="developer@securlav.it" commit -q -F msg.txt
  git push -q origin master
  ```

- **No** `Co-Authored-By`, `Claude-Session` or similar lines, and **no
  mention of Claude, Anthropic or an assistant** in commits, code, documents
  or releases.
- Work happens directly on `master`, pushing after each commit.
- **Bilingual** commit message: Italian first (title + body), then a line
  `--- English ---`, then the same in English. Example:

  ```
  WHDLoad: gli sprite riaccesi dal copper a metà quadro (la rana di Superfrog)

  Una scrittura di SPRxPOS/CTL riarma lo sprite: ...

  --- English ---

  WHDLoad: sprites re-armed by the copper mid-frame (Superfrog's frog)

  A write to SPRxPOS/CTL re-arms the sprite: ...
  ```

- Never put the user's personal email addresses in requests to external
  services.

### 2.2 Documentation always in two languages

Every document exists in Italian and English: `README.md` + `README.en.md`,
`WHDLOAD.md` + `WHDLOAD.en.md`, this file + `STATO_DEI_LAVORI.md`; in the
zips `LEGGIMI.txt` + `README.txt`. `RELEASES.md` has `### Italiano` and
`### English` in every section. Messages ami68x shows the user follow the
system's language (`host_italian()` in `src/util.c`).

### 2.3 Licences, and what must NOT go into the repository

- **Kickstart ROMs**: they are the user's. ami68x must never contain,
  download or distribute any. The user puts them in `Devs/Kickstarts` (or
  points to them with `AMI68X_KICKSTARTS`); on Windows also in
  `%USERPROFILE%\.ami68x\Kickstarts`.
- **AmigaOS 3.1 / Workbench and Extras floppies** (commercial, Cloanto):
  never in the repository, never HDFs made from them.
  `tools/crea-hdf-wb31.py` builds the HDF from the user's own floppies, on
  their PC. An HDF with AmigaOS inside is never published.
- **workbench.library 40.5**: a free download from Cloanto
  (`tools/get-wblib.sh`), but Cloanto keeps the rights: never write that it is
  "freely redistributable".
- **WHDLoad**: its core is "All rights reserved". The WHDLoad binary is
  never run nor distributed; ami68x reimplements its role (resload).
  WHDLoad's development files (includes, DEV, QA suite) do **not** go into
  the repository: the tests download them into `tests/aminet/` (in
  `.gitignore`).
- **Game/demo Slaves and data**: local for tests only, never in the
  repository. **Game screenshots** may go into `docs/`.
- **WDelta/WPatch**: don't copy their code; running their binaries was
  denied: don't try again.
- **WinUAE** (GPL): reference reading only, never copy code from it. The HD
  filter follows the xBR idea but is written from scratch.
- **NewIcons 4.6**: downloaded at build time with a SHA check, never
  committed. **StandardGlowIcons** and other icon sets or third-party
  utilities: **not redistributed** (StandardGlowIcons' readme gives no such
  permission); ami68x only offers to download them from Aminet onto the
  user's PC.
- **Personal Paint**, **Deluxe Paint IV**, the ABasiC ADF: local only, no
  files or screenshots in the repository.
- No `.RTB` files.
- The decrunchers derived from *ancient* carry a BSD notice that must stay
  in `src/decrunch.c` and `dist/NOTICES.txt`.

### 2.4 Releases

- **Creating, editing or deleting GitHub Releases through the API is
  forbidden.** The user publishes them by hand. Only reads are allowed, for
  example:

  ```
  gh api repos/secur-hub/ami68x/releases/tags/v0.2.31 --jq .published_at
  ```

- Once a release is published, the workflows `.github/workflows/windows.yml`
  and `macos.yml` build and attach `ami68x-windows.zip` and
  `ami68x-macos.zip` by themselves.
- The user gets a **prefilled link**, whole and written in the message, to
  open from the PC:

  ```
  https://github.com/secur-hub/ami68x/releases/new?tag=vX.Y.Z&target=master&title=ami68x%20vX.Y.Z&body=<URL-encoded text>
  ```

  The `body` is the text of the `## vX.Y.Z` section of `RELEASES.md` (from
  the line after its title to the previous section), URL-encoded. A small
  Python script with `urllib.parse.quote` does it.
- **Before giving the link always check whether the tag is already
  published.** If so, new fixes go into a **new** section (`vX.Y.Z+1`) at the
  top of `RELEASES.md`. The user has published several times while work was
  going on.
- Each section of `RELEASES.md` looks like this:

  ```
  ## v0.2.31

  ### Italiano

  Correzioni:
  - WHDLoad: **...**. Explanation for the user, in Italian.

  Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

  ### English

  Fixes:
  - ...

  Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically
  ```

- Current state: published up to **v0.2.39**. The next fixes go in the
  section **v0.2.40** of `RELEASES.md`.
- If a release is left without zips, look at the workflows in Actions: the
  likeliest cause is an outside service (see §7.8). Re-running them ("Re-run
  failed jobs") is for the user, as it attaches files to the release.

## 3. What ami68x is

A "Rosetta-like" translator that runs Amiga 68k programs on x86-64 PCs
(Linux, Windows, macOS Intel and Apple Silicon through Rosetta 2):

- **CPU**: 68000/68020/68030 interpreter with FPU + **x86-64 JIT** (block
  translation, flag liveness, block chaining, IBTC, 68k registers kept in host
  registers across blocks too, self-modifying code detection).
- **AmigaOS in HLE** (rewritten in C, no ROM): exec (tasks on coroutines,
  priorities, preemption), dos (also handlers from disk, packets),
  intuition, graphics, layers, gadtools, asl, BOOPSI with the system
  classes, icon, workbench, diskfont, console, iffparse, datatypes,
  audio.device/ahi.device, reqtools, colorwheel/gradientslider,
  cybergraphics (RTG), locale, lowlevel, a native amigaguide.datatype. MUI 3.8
  runs with its demos.
- **Disks**: ADF/HDF with a native OFS/FFS filesystem, booting a whole disk
  (Startup-Sequence with a native script interpreter). Real Workbench 3.1
  from disk (Cloanto's workbench.library 40.5), IPrefs, ScreenMode,
  backdrops, GlowIcons/NewIcons in true colour.
- **Windows**: each Amiga window is a borderless SDL2 window on the PC's
  desktop; the Workbench is the desktop; menus at the top of the screen.
- **WHDLoad mode** (`--whdload`): emulates an Amiga 500/1200 at chip level
  (Agnus/Alice, Denise/Lisa, Paula, CIAs, copper, blitter, sprites, AGA) to
  run games and demos with **WHDLoad Slaves**, without the WHDLoad binary.
  Details in `WHDLOAD.en.md`.
- **Launcher / Settings** (`src/launcher.c`): a window to choose the
  Workbench (HDF), the options, the file associations on Windows (.adf .hdf
  .slave .lha), the icon set.

## 4. Repository layout

- `src/` – all the C code. The main parts:
  - CPU: `cpu.c`, `cpu.h`, `fpu.inc`, `translate.c`, `jit_x64.c`, `cputime.c`.
  - Memory and start: `mem.c`, `hunk.c`, `main.c` (options, assigns, the
    signal/exception handling of chip accesses, `os_shutdown`, `os_restart`).
  - Operating system: `os*.c`, `intuition.c`, `gfx.c`, `*.inc` (libraries),
    `lowlevel.c`, `iffparse.c`, `dtformats.c`, `audio.c`, `lha.c`,
    `decrunch.c`.
  - Chips (outside WHDLoad too): `chip_custom.c`, `chip_host.c`, `chip.h`.
  - Display: `display_sdl.c` (windows, filters, toolbar, message boxes),
    `display_none.c`, `display.h`, `hd_scale.c/.h` (HD filter),
    `gpu_d3d11.c`, `gpu.h`, `src/ultra/` (Ultra filter, Windows only).
  - WHDLoad: `whd.h`, `whd_cpu.c` (the CPU as WHDLoad leaves it, exceptions,
    protected pages), `whd_chips.c` (emulated clock, frames, CIAs, Turbo,
    statistics), `whd_display.c` (copper, bitplanes, sprites, Denise/Lisa,
    window and toolbar), `whd_paula.c` (audio), `whd_input.c` (joystick,
    mouse, CD32 pad, keyboard), `whd_resload.c` (resload functions, options,
    known games), `whd_files.c`, `whd_vfs.c` (Data= as a LhA/Zip archive),
    `whd_kick.c` (kickemu with the user's Kickstart), `whd_patch.c`,
    `whd_slave.c`, `whd_state.c` (save states).
  - NetBSD: `unix.h`, `unix_cpu.c`, `unix_mmu.inc`, `unix_hw.c`,
    `unix_disp.c` (§7.16).
  - Windows: `win32.c`, `src/win/`.
  - `launcher.c` – the Settings window and the Workbench choices.
- `tests/` – `run_all.sh`, `run_whd.sh` (WHDLoad tests written in assembler
  in `tests/whd/*.s`), `run_lha.sh`, `run_gui.sh`, `cputest.c` (differential
  comparison with Musashi), `jittest.c`, `lhatest.c`, Amiga test programs in
  `tests/amiga/`, the vbcc toolchain in `tests/vbcc`.
- `tools/` – `build-windows.sh`, `build-macos.sh`, `get-wblib.sh`,
  `crea-hdf-wb31.py`, etc.
- `dist/` – the zips' files (LEGGIMI/README, NOTICES.txt, logo, macos,
  windows).
- `docs/` – screenshots used in the READMEs (games too).
- `libs/` – workbench.library 40.5 (downloaded from Cloanto).
- `README.md/.en.md`, `WHDLOAD.md/.en.md`, `RELEASES.md`, this file.

## 5. Building and testing

- Linux: `make -j8` → `./ami68x`. Dependencies: SDL2, libpng, gcc.
- Tests: `make check` (must end with code 0; about 190 checks ok, WHDLoad QA
  suite 324 ok). The "display pace 100 Hz" test can fail on a busy machine:
  run it again alone.
- Windows (cross-compiled with mingw-w64):
  `make clean && make WIN=1 SDL2_WIN=<SDL2-2.30.x/x86_64-w64-mingw32> PNG_WIN=<libpng prefix> -j8`
  gives `ami68x.exe` (no console) and `ami68x.com` (for the Command Prompt;
  it needs `ami68x.exe` in the same folder). Then `make clean && make` to go
  back to the Linux build. The `windows.yml` workflow uses
  `tools/build-windows.sh`.
- Wine can run the exe: `WINEDEBUG=-all wine64 ami68x.exe ...`.
- macOS: `tools/build-macos.sh` (workflow on an Intel runner).

### 5.1 Variables for WHDLoad tests (windowless, automatic)

- `AMI68X_KICKSTARTS=<folder>` – where the user's ROMs are.
- `AMI68X_WHDFAST=1` – doesn't wait for real time.
- `AMI68X_WHDNODISP=1` – no window.
- `AMI68X_AUDIO=none` – no audio; `AMI68X_WHDWAV=file.wav` records it.
- `AMI68X_WHDKEYS="frame:hex,..."` – keys (`$59` = F10, quits).
- `AMI68X_WHDJOY="frame:hexbits,..."` – joystick: DJ_RIGHT 1, LEFT 2, DOWN 4,
  UP 8, FIRE 0x10, FIRE2 0x20, PLAY 0x40, ..., PAD 0x8000.
- `AMI68X_WHDMOUSE="frame:dx/dy/buttons,..."` – mouse (buttons: 1 left,
  2 right, 4 middle).
- `AMI68X_WHDSHOT="frame:file.bmp,..."` – screenshots.
- `AMI68X_WHDSTATS=1` – statistics at the end (host work per frame, late
  frames, CPU, audio).
- `AMI68X_WHDBOX=1` – each change of the part of the frame shown with the
  stretch and zoom fits (on Windows it goes to `whdload.log`).
- `AMI68X_WHDTRACE=1` – trace.
- For "real" runs with a window on a headless Linux: `Xvfb :78 -screen 0
  1920x1080x24 &` and `DISPLAY=:78`; screenshots with `import -window root`.

Example:

```
AMI68X_KICKSTARTS=~/Kickstarts AMI68X_WHDFAST=1 AMI68X_WHDNODISP=1 AMI68X_AUDIO=none \
AMI68X_WHDSHOT="2000:shot.bmp" AMI68X_WHDKEYS="2010:59" \
./ami68x --whdload Game.slave
```

The test games (Slaves and data) are supplied by the user: **they are not in
the repository** and must not be added.

## 6. History of the work (in order)

The `git log` (over 150 commits, bilingual messages) is the full source. In
short:

1. **Core**: block translator for the 68k, hunk loader,
   exec/dos/utility/math, differential tests against Musashi, programs built
   with vbcc, Aminet binaries (LhA).
2. A native **x86-64 JIT**, faster and faster.
3. **Intuition and graphics on SDL2**, menus, GadTools, asl, BOOPSI, fonts,
   multitasking, console, RTG, audio, datatypes, MUI 3.8, reqtools.
4. **ADF/HDF** with OFS/FFS, AmigaOS 3.1 commands from floppy, the real
   Workbench 3.1, borderless windows, menus at the top, colour icons, IPrefs,
   backdrops, Personal Paint, icon themes, booting a whole disk.
5. **Windows** (exe, workflow, file associations) and **macOS**.
6. **WHDLoad**, in stages M2–M8: resload, decrunchers, the CPU as WHDLoad
   leaves it, custom chips + CIAs, copper/bitplanes/sprites,
   blitter/Paula/joystick, first games; then Data= as an archive, AGA,
   kickemu, resload_Delta, NTSC, 31 kHz modes, CD32 pad, shadow memory,
   smooth scrolling (vsync, 50 Hz), save states, toolbar, Turbo and automatic
   Turbo, SteadyColors, filters (CRT, soft, smooth, sharp, **super** by
   default, **HD**), format (full picture by default).
7. **Launcher**: Settings window, double click on .adf/.hdf/.slave/.lha,
   errors in a dialog, no visible console when games start.
8. Fixes for games the user reported: The Settlers (colours and audio, late
   copper writes), Flashback (in-game audio), Monkey Island (backgrounds,
   ExpMem), Cannon Fodder CD32, North & South (pointer), Oscar AGA (band on
   the left, BPLCON1; it must stay at A500 speed), Zool AGA (Turbo ×4 through
   the known games list), Another World (fine), Addams Family (keyboard as
   joystick).

## 7. The latest sessions in detail (v0.2.26 – v0.2.40)

### 7.1 Super Street Fighter II Turbo: fire didn't confirm the fighter (v0.2.26)

The game reads only the CD32 pad protocol. Port 1 now **always** answers as a
CD32 pad when POTGO sets OUTRX=1 and DATRX=0 (the `DJ_PAD` condition was
removed from `whd_input_potgo`). Fire = red, FIRE2 = blue. ReadJoyPort still
says JOYSTK unless DJ_PAD. CIA-A PRA read: a pressed button pulls the pin low
even when driven high, except bit 7 while the pad shifts
(`v &= ~(g_whd.fire & (whd_input_pad_shift() ? 0x40 : 0xC0))` in
`whd_chips.c`). Test `tests/whd/cd32pad.s` updated.

### 7.2 HD filter (v0.2.27, improved later)

`src/hd_scale.c`: an xBR-like 4× edge reconstruction, written from scratch.
YUV-weighted distance (dy·48 + du·7 + dv·6), a corner rule comparing "along"
and "across", 45°, flat and steep lines, antialiased coverage with
`cov[4][16]` tables, a first "melt" of the dithering as in the super filter.
`DISP_HD = 5` in `display.h`; `hd_make` in `display_sdl.c` makes a 4×
texture the GPU scales linearly. Filter names and order in `launcher.c`,
`whd_resload.c` (`filter_names[6]`), `whd_display.c` (the toolbar's filter
cycle). Option `Filter=HD`.

- v0.2.29: work shared among cores (a pthread pool of cores−1, at most 8
  bands; the caller does band 0); same picture.
- v0.2.31: **only the rows that change**. `hd_scale(a, w, h, o, work, y0,
  y1)` redoes only rows y0..y1; `hd_make` compares the frame with the
  previous one, finds the band that changed (widened by 4 rows) and updates
  only that part of the texture. Everything is redone if another filter drew
  in between (`hd_stale`) or sizes/buffers change. A test program verified the
  partial result is byte-for-byte the full one. In The Settlers: 54% of a core
  instead of 92%.

### 7.3 Workbench resolution from ScreenMode (v0.2.28, redone in v0.2.39)

The Workbench is the PC's desktop: the resolution chosen in ScreenMode
decides how big an Amiga pixel is (`g_disp_scale`, a `double` in 64ths).
`wb_screen_size(w,h)` in `intuition.c`, called from SetIPrefs (type 1). The
rule: the biggest scale with which the columns and lines chosen all fit the
desktop, with at least 640 columns and never under 1; if it is less than 8%
over a whole number, that number. On 1920x1080: 640x256 → 3, 640x480 → 2.25,
640x512 → 2, 800x600 → 1.8, 1024x768 → 1.4.

The user (23/12): with Use or Save the resolution did not change, not even
after a restart. ScreenMode, the files and IPrefs' notification were fine. The
faults: the whole, truncated scale (800x600 gave the default one, from 1024 up
always 1); with Windows at 125% the display mode says 1920 but the windows lived
in 1536; with windows open nothing changed. Now it applies at once: the open
windows adapt, and `os_restart()` with its message is gone. `disp_own_pixels()`
puts the Workbench's thread alone in the display's real pixels (not the games
nor the Settings). Between two Amiga pixels the colour is mixed in proportion
(`put_picture`). With "Default" ScreenMode passes ~0 and the size comes from the
mode (`gfx_mode_size`). Tests: `AMI68X_DESKTOP=WxH`, the events `desktop` and
`hostsnap`, `tests/vbcc/risoluzione.c`.

### 7.4 GlowIcons from Aminet (v0.2.28)

In the launcher: `glow_path/lha_ok/glow_fetch` download
`https://aminet.net/pix/gicon/StandardGlowIcons.lha` into the exe's folder
(Windows: `URLDownloadToFileA` loaded from urlmon.dll; elsewhere `curl`).
Check: `-lh` at offset 2 and a size > 100000. The click in the interface and
the Windows download were not tried.

### 7.5 Superfrog: the frog was invisible (v0.2.30)

The game reuses sprites lower down: the copper rewrites SPRxPT, SPRxPOS and
SPRxCTL mid-frame. ami68x took a sprite switched off at the top as "done"
(state 3) and ignored it until the next frame. Fix in `spr_written`
(`whd_display.c`): a POS/CTL write puts the sprite back in state 1 (waiting
for the new vertical start, with the pointer as it is). It holds for every
game doing the same.

### 7.6 The Settlers: right button (v0.2.31)

In tests the right button works (held down while the mouse moves, it scrolls
the map; POTGOR DATLY goes to 0). Likely cause of the user's problem: a quick
click, pressed and released between two frames, was never seen by the game.
Now in `whd_input.c` a pressed button stays down for at least a frame
(`mb_new`, `mb_up`, `mb_late`). **To be confirmed with the user** (flags,
buildings). The user has a touchpad and cannot hold the right button while
pressing the left (geologists: right on the flag, then left): since v0.2.33
the **Menu** key held down is the right button (in `display_sdl.c`, game
windows only). Tried: with Menu held and the mouse moving, the map scrolls.

### 7.7 Superfrog: intro music slowing down (v0.2.31)

In the emulation the music keeps a steady tempo (counted the audio channel
starts per emulated time). The problem was the host's cost: the intro reads
VHPOSR about 2,600 times a frame, and each read from JIT code goes through a
memory access trap (SIGSEGV on Linux, a vectored exception on Windows,
slower). The intro cost ~8.5 ms a frame against the game's 5. (Correction,
22/12: games run with the JIT off, the trap came from the interpreter; see
§7.11.) Fix in
`whd_tick` (`whd_chips.c`): when the same block repeats reading the beam
(`beam_reads`), it is a wait; between two reads the emulated time moves on an
eighth of a line (`whd_idle(cyc + g_whd_line_cc / 4)`). Result over the first
1200 frames: from 5.4 to 3.3 ms on average, peak from 15 to 7.9 ms. The
next step, doing without the trap, is in §7.11.

### 7.8 Release v0.2.32 without zips: Aminet down during the build

The workflows download NewIcons46.lha from Aminet; that day Aminet answered
503 and cut the download off, and the build stopped (the code compiled). Now
`tools/fetch-newicons.sh` tries 5 mirrors (http too: the archive is checked
with its SHA-256) in 4 rounds a minute apart, and the workflows keep the
archive in the Actions cache (`actions/cache`, key `newicons46-143250aa`).
The user re-ran the failed build by hand and v0.2.32 got its zips.

### 7.9 Amiga Unix (AMIX): not possible (the answer given to the user)

The user tried an AMIX 1.1.4 boot HDF for the Z3660 board (an RDB with an
AMIXBOOT partition, the Startup-Sequence runs `BOOT/amix-cdboot`, which loads
the kernel from `BOOT/K30` or `BOOT/K46`). AMIX takes the machine over: it
needs the 68030/68040's MMU, the whole hardware (SCSI, the Z3660's graphics)
and no AmigaOS underneath. ami68x emulates neither the MMU nor a whole
machine, so it cannot be done without writing another emulator. Advised:
WinUAE (A3000 with MMU and SCSI, AMIX 2.1) or a real Z3660. AMIX is Commodore
software: it does not go into the repository. Don't reopen the matter unless
the user explicitly asks.

Since v0.2.36 there is an MMU, but only in the NetBSD mode (§7.16): AMIX would
still need the Amiga 3000 with its SCSI.

### 7.10 The Settlers: geologists with a touchpad (v0.2.33)

For the geologists the game wants the right button held on the flag and then
the left one. A touchpad's right click (two fingers) is released at once, so
the combination is impossible. In game windows the **Menu key** (between Alt
Gr and the right Ctrl), while held, sends the right button's events
(`display_sdl.c`, `SDL_SCANCODE_APPLICATION` → `DE_BUTTON` 3). Tried: with
Menu held and the mouse moving, the map scrolls. The whole geologist
procedure was not tried in the automatic tests. If the user's laptop has no
Menu key, another key is chosen with them (the right Ctrl was suggested, but
with JoyKeys it is fire).

### 7.11 Custom registers and CIAs without the trap (v0.2.34)

The WHDLoad mode runs **on the interpreter only** (`g_use_jit = 0` in
`whd_resload.c`: time is counted instruction by instruction), so a direct call
in the JIT would have made no game lighter. The same idea is now in the
interpreter: `cpu.c` has its own `rd8`...`wr32`, which for the addresses from
the CIAs to the custom chips call `g_mmio` (`mem.h`), that is `mmio_direct` in
`main.c`. It does on the registers what `on_mmio` did, with the same
`chip_acc`, without a host exception. The trap remains for the JIT (outside
WHDLoad) and for the pages of `resload_Protect*`.

- `AMI68X_CHIPTRAP=1` sends every access through the trap again, to compare.
- Measured on the user's PC (i3-1005G1, Windows, no window, CPU time a frame,
  v0.2.33 → now): Superfrog's game 3.46 → 2.66 ms, its intro 3.94 → 3.17, The
  Settlers 4.36 → 3.58, Cannon Fodder CD32 3.15 → 2.81, Oscar AGA the same
  (3.5).
- Pictures and sound byte for byte those of v0.2.33 in those games and in Zool
  AGA (the first frames, with no input from the player).
- **Where the time goes now**: sampling Oscar and The Settlers, about 75% was
  in `whd_display_line` (`whd_display.c`): see §7.12.
- **Seen, not touched**: `chip_read16` counts the reads of a wait
  (`g_chip_polls`, for the automatic Turbo) only with `g_in_insn` on, but its
  callers (`on_mmio`, and now `mmio_direct`) turn that off first: for registers
  and CIAs the count has always been zero. Fixing it changes what the automatic
  Turbo does, so it needs trying on its own.

### 7.12 Lighter drawing of the lines (v0.2.34)

`render_line` in `whd_display.c` looked at every pixel one by one: a bit at a
time for each bitplane, then every condition (mode, border, sprites, copper
writes) at each pixel. Now:

- the bitplanes are decoded 8 pixels at a time with tables (`px_tables`,
  `plane_word`), and only the words that touch the picture;
- the line is drawn **in stretches**: up to the next copper write or the
  window's edge only the pixels change, so there is a simple loop for each
  mode (dual playfield, HAM8, HAM6, half-brite, plain);
- the sprites go on top afterwards, only where there are any;
- in `cop_line`, a WAIT for a line further down no longer runs along the whole
  current line.

Measured on the user's PC (as in §7.11, v0.2.33 → registers only → now, ms a
frame): Superfrog 5.05 → 2.76 → 1.43; its intro 3.49 → 3.31 → 1.59; The Settlers
3.33 → 3.02 → 1.35; Cannon Fodder CD32 3.96 → 3.49 → 1.59; Oscar AGA 3.49 → 3.54
→ 1.90. The figures vary from one series to another (v0.2.33 also gave 3.46 in
Superfrog): what counts is the comparison within a series.

The picture must stay **identical**, oddities included. Checked with 12,000
random frames (registers, copper, sprites, CPU writes in mid-frame, ECS and
AGA, 15 and 31 kHz) drawn by the old and the new code, and with the pictures
and sound of those games and of Zool AGA. Whoever touches `render_line` should
make the same comparison with the version before: `tests/linefuzz.c` (the
commands are at the top of the file; it is not in `make check`).

### 7.13 MUI: the Guru and the pages of the preferences (v0.2.35)

Three defects, found by clicking at random in the programs of MUI 3.8:

- **Guru** on a click on the image below the list of the preferences:
  `ParseIX` wrote 16 bytes into an `InputXpression`, which is 12. MUI keeps it
  on the stack, and the 4 extra bytes wiped the return address. `ParseIX` and
  `MatchIX` (`os_misc.c`) are now real (class, qualifiers with the synonyms,
  `upstroke`, keys); there are still no Commodities hotkeys.
- **Pages that did not open** (all but Info, Buttons and Scrollbars):
  `WindowLimits` always answered TRUE. A minimum larger than the window, or a
  maximum smaller than it, is to be ignored with the answer FALSE: that is how
  MUI knows it has to make the window larger.
- **The old drawing stayed underneath** once the window was larger: a
  `WA_BackFill` hook that draws with a *copy* of the RastPort it got (no Layer)
  ended up outside the window. `tgt_get` (`gfx.c`) now knows the stand-in
  BitMap, as the blits already did.

New tests in `tastiera.c` (with guard bytes around the structure), `finestra.c`
and `sfondi.c`; with MUI extracted, `run_gui.sh` tries the click too.

### 7.14 Deluxe Paint IV from its floppy (v0.2.36)

Three defects, depending on how it is opened:

- **Double click on the ADF**: the floppy boots with the `LoadWB` of 1.2, which
  looks for the ROM's module `workbench.task` with `FindResident`, takes the
  segment that follows the RomTag (`(RomTag + 42) >> 2`), gives it to
  `CreateProc` and sends it a message (the path at 20, `-debug` at 24).
  `FindResident` (`os_exec.c`) now has that module: a small 68k program of ours
  that calls `StartWorkbench(flags, path)` (-42) and replies. Any other name
  gets 0.
- **From the hard disk's Workbench**: "Can't open font dpaint.font 8". DPaint
  runs `assign FONTS: "DPaintIV:fonts"`, but `hd_assign_lock`
  (`dos_handler.inc`) changed the lock and not the port (`dol_Task`): requests
  still went to the other disk. Also fixed: an assign moved from a disk to a
  host directory, and `AssignLock(name, 0)`, which did nothing.
- **"Not enough memory to animate"**: the limit of `-a 30` now holds by itself
  for the programs with that name (`is_dpaint`, `os_exec.c`).

Tests: `processi.c` (a small 1.3 LoadWB), `sudisco.c` (assigns between two
disks) and `vista` copied as `dpaint`. The tests' folder already has a disk
named "Prova", mounted by itself: do not use `PROVA:` as an assign.

Then the user saw that the toolbar was right in Lo-Res only:

- **Black buttons in the other formats**: DPaint stretches the pictures
  downwards with a BitMap whose `BytesPerRow` is 0 (every line is the same one)
  and moves the plane pointers itself. To us zero bytes meant zero pixels, so
  the source read as empty: now there is `bm_src` (`gfx.c`), for sources only.
- **64 colours**: on an Extra Halfbrite screen colours 32–63 were black.
  `gfx_halfbrite` makes them from the first 32 at each palette change.
- **HAM**: `cv_ham` (`gfx.c`) decodes the pixels when the screen is shown (HAM6
  and HAM8); the canvas keeps the pens, as before. In DPaint the toolbar and
  drawing with the base colours were tried; mixed tints only by the test.

Tests: `pittura.c` (`BytesPerRow` 0) and `mezzetinte.c` (EHB and HAM).

### 7.15 Civilization AGA: `TDREASON_MUSTREG` (v0.2.36)

The Slave (1.1, 14 Dec 2009) reads `WHDLTAG_Private3` ($88000005) and stops if
it is 0: WHDLoad not registered. The tag is not documented: its meaning comes
from the Slave's code. Registration ended with WHDLoad 18.2 (23 Dec 2015) and
we say we are 20, so `r_Control` (`whd_resload.c`) now gives 1. Test in
`tests/whd/ntsc.s`.

The user then saw it stuck at the presentation: at an A500's speed the game
takes about 4 minutes to make the world, with an intro that cannot be skipped.
It is now one of the `known_games`, with `Turbo=8`: pressing Return at once,
from the start to the map it takes about 80 seconds instead of over 6. Founding a
city and some turns were tried. Return skips the titles, the mouse does not.

### 7.16 NetBSD/amiga (v0.2.36, experimental; screen and X since v0.2.37)

Asked for by the user ("let's try NetBSD"). `ami68x --netbsd` (`unix_run`,
`unix_hw.c`) does `loadbsd`'s job: it puts the kernel at the start of the fast
RAM ($08000000) with the registers and the memory table it expects.

- **CPU**: `unix_cpu.c` includes `cpu.c` a second time with `CPU_MMU`: the same
  handlers, but every access goes through the address translation. Interpreter
  only; the Workbench and WHDLoad use the normal build. A bus error puts the
  registers back as before the instruction (`snap`) and builds the frame $A
  (data) or $B (code); after `RTE` the instruction starts again.
- **Machine**: two CIAs, the serial port as the console, INTENA/INTREQ, VBL,
  RP5C01, the A4000's IDE. No sound, floppies, Zorro or SCSI.
- **Time** is the number of instructions, `per` for each tick of the E clock.
  `per` starts at 32 (about 22.7 million a second) and `speed()` takes it to 80%
  of what the PC can do, measured only over stretches where the CPU never stops.
  With `AMI68X_UNIXFAST=1` it stays 32 (repeatable tests).
- **Screen** (`-g`, `unix_disp.c`): the kernel is told "AGA" in place of "serial
  console". The picture is made once a frame from the copper list and the
  bitplanes, with no sprites and no blitter (NetBSD does not use them). It takes
  the WSCONS kernel: 640×400 in 256 colours, X server `wsfb`, which configures
  itself.
- **Keyboard**: NetBSD/amiga starts with the American map and has no Italian one.
  The host says the character and ami68x sends the American key that types it,
  with or without Shift.
- **MMU**: NetBSD flushes the translations about 200 times a second; the entries
  carry a number (`epoch`) and a flush changes it, without going over the table.
- **Tried and dropped**: keeping the registers (`snap`) only for instructions
  that can fail. The same CPU time, more risks.
- **The INSTALL kernel** has no ramdisk: its root is `miniroot.fs`. With more
  disks and nothing said it starts from the highest number.
- **Found on the way**: `FMOVEM -(An)` read the register list the wrong way
  round (for FP2 it saved FP5). It had been so since the first commit and
  concerned the Amiga's FPU programs too. In NetBSD it showed as `ping` with
  `time=nan`.
- **Tests**: `tests/unix/mmu.S` in `run_all.sh`; by hand, with
  `AMI68X_UNIXKEYS` (see `unix_hw.c`), files, processes, `fsck`, a reboot and
  the Windows console. For the screen, `AMI68X_UNIXSHOT` and `AMI68X_UNIXINPUT`
  (see `unix_disp.c`).
- **Complete installation** (23/12, on B's PC): a 2 GB disk (4160 cylinders, 16
  heads, 63 sectors) with an RDB, partitions NBROOT (`$4E425207`) and NBSWAP
  (`$4E425301`). Second disk: `miniroot.fs` followed by the sets as `.tar` files
  at multiples of 1 MB, read with `dd if=/dev/rwd1c bs=1m skip=N count=M | tar
  xpf -`. Then `MAKEDEV all`, `/etc/fstab`, `rc.conf` (`rc_configured=YES`,
  `wscons=YES`), `ttyE1`–`ttyE3` on in `/etc/ttys`.
- NetBSD's kernel, miniroot, sets and disks do not go into the repository.
- **`ami68x-netbsd.zip`**, asked for by the user, who attaches it to the release
  by hand: the WSCONS kernel and the installed disk, without the tests' logs and
  `entropy-file`, with instructions, licences and the address of the sources. It
  does not depend on ami68x's version (v0.2.37 or later): later releases need
  only point to that one.

### 7.17 Toki: damaged characters and wrong lines at the bottom (v0.2.37)

Reported by the user on 23/12 with two photos from their PC (v0.2.36, level 1):
black around Toki while he walks, damaged monsters, dashes on the last strip
above the panel.

**Cause.** The blitter wrote everything to memory as soon as it started; only
BBUSY lasted the right time. Toki waits for line 200, writes the other
picture's pointers in the copper list (they count from the next frame) and
starts **at once** to draw the next one in the picture the beam is still
showing (the game takes lines 60–236). On an Amiga the blit starts from the top
and never reaches the beam; here it was over already, and the last lines
showed pieces of the next picture. Each picture lasts two frames: the second
was damaged, so the fault flickered. With Turbo it was worse (the game starts
earlier: 8–10 damaged lines). `Custom3` has no part in it: the game always waits.

**Fix** (`whd_chips.c`, "the blitter's time"). For the program the data are
still there at once, so games that do not wait run as before. The **beam**
instead sees the blit go on: `blit_save` keeps the words an area blit is about
to change, and `render_line` (`whd_blit_line`, `whd_blit_seen`) takes from
there the ones the blitter has not got to yet. The time now counts the bus: the
refresh (4 clocks a line) and the bitplanes (`whd_display_bus`); the copper,
the sprites, audio and the CPU are not counted. Left out: line blits, those
with a negative modulo, those under `resload_Protect`, and
saved states (a blit half done is seen as over).

**Checks.** In Toki the two frames of each picture must be equal: of 64 pairs
(frames 1000–1331) 48 differed before, 0 do now, both at an A500's speed and
with Turbo=4. New test `tests/whd/blitbeam.s`. `linefuzz` (§7.12): 12,000 frames
the same as before. Twelve other games, 12 pictures each: five are identical,
the others differ only in the moment (blits last a little longer), no picture is
damaged. Time per frame on the PC: as before.

**Not reproduced on its own**: the black rectangle around the body. The tests
showed the legs and the monsters with wrong colours in the lower part, but not a
separate black rectangle; the black strip under the grass belongs to the level.
The user tried the fix on their PC on 23/12: "Toki looks right now".

### 7.18 Framing when a level starts, Toki's strip, Oscar's panel (v0.2.38)

Three faults the user reported on 23/12, all in `whd_display.c`.

- **The picture settling once** shortly after a level starts (Toki, Oscar,
  Superfrog). The "stretch" fit shows the union of the last 100–200 frames'
  pictures: the previous screen's, if larger, still counted for 2–4 seconds.
  Now `box_scene` starts afresh when the frame is a single colour (the break
  between two screens), or when size and contents change together (Oscar goes
  from loading to the level with no black). The slow shrinking stays for the
  cases not recognised.
- **Black strip at the left in Toki**. The window (DIW) goes from 145 to 400,
  but the data (DDF from $50) start at 177: 32 empty pixels, which on an Amiga
  look like the border. Now only the part with data counts.
- **Oscar's panel** 16 pixels too far left. It uses FMODE 1 with DDFSTRT $30:
  with fetches of 2 or 4 words the data come out only at every whole block,
  counted from $38 (`late` in `render_line`). The level starts from $28, already
  aligned, and was right.

New test `tests/whd/fit.s` (two checks), with `AMI68X_WHDBOX`. Twelve games, 12
pictures each: the same as before but for Oscar's panel; the framing changes
fall on black or together with the change of screen. Linux suite: whd 193 ok (2
new), gui 440, 0 FAIL. The user tried it on
their PC on 23/12: it is fine.

### 7.19 State slots, questions and resuming at the start (v0.2.39)

Asked for by the user on 23/12. All of it is in WHDLOAD.en.md §25. Six slots
(`<Slave>.state`, `<Slave>.2.state` … `.6.state`); the panel is
`src/whd_panel.c` (drawing and events only), run by `whd_display.c` in place of
the game's frames, over the picture with the `disp_ui_*` calls. Thumbnail, date
and checksum are at the end of the file, so older states still work. Resuming
(`whd_state_resume`) loads before the Slave's first instruction: if the state is
from after `resload_LoadKick` it also puts the Kickstart's image back at the
ROM's address. `Resume=` is in `whdload.prefs`. With no window it never asks;
for the tests `AMI68X_WHDUI`. Tried: Oscar AGA and North & South, resumed in
another run, give a picture identical byte for byte 150 frames later.

### 7.20 MagicMenu (v0.2.39)

The user (23/12): MagicMenu, though active, did not change the Workbench's
menus. Its patches of intuition and its input handler do not reach the menus,
which the host draws over windows of its own. Running them would need a single
Workbench screen: instead `src/magicmenu.inc` (included by `intuition.c`) reads
its preferences (`ENV:MagicMenu.prefs`, then the editor's messages to its port,
seen by `PutMsg`) and the host's menus follow them, while the broker "Magic
Menu" exists, is active and is enabled. `commodities.library` now has a real
list of brokers, with Exchange's commands; there are still no hotkeys. Not
done: transparency and the shadow's strength on the Workbench (they are there
on 15 to 32-bit screens), the "non-blocking" use, moving the pointer.

MagicMenu starts by itself only from `SYS:WBStartup`. On the user's disk C put it
there on 23/12, as they asked; on the one `tools/crea-hdf-wb31.py` makes it is in
`Programmi` and has to be started by hand. With "hold and release" (their
preference) a quick right click opens and closes the menu: the button has to be
held. The user tried it on 23/12: it is fine.

Linux suite on the three jobs together (§7.3, §7.19, §7.20): whd 210 ok (17 new),
gui 473 (33 new), 0 FAIL.

### 7.21 A `RAM:` for each ami68x started from a disk (v0.2.40)

The directory of `RAM:` (`<temporary>/ami68x-ram-<uid>-boot`) had a fixed name
and is emptied at every start from a disk: a second ami68x deleted the files of
the first one, still open. Now `ram_own` (`main.c`) holds the directory with a
locked file next to it (`….lock`, `host_hold_file`: `flock`, on Windows a file
opened with no sharing), which the system lets go even after a forced end; if it
is taken, it uses `-boot-2`, `-boot-3`… Versions up to v0.2.39 know nothing of the
lock: open together with a new one, they still empty it. Programs started without
a disk share theirs (`ami68x-ram-<uid>`, never emptied), as before. Not touched:
the same `.hdf` open in two ami68x at once, both writing without knowing of the
other.

Tests: `ramdue` in the suite (two disks together, then a third start); gui 481 ok,
0 FAIL. On Windows two Workbench 3.1 together, one ended by force.

### 7.22 The "Ultra" filter and the remembered filter (v0.2.40)

The user wanted games "almost re-rendered", with sound and play still smooth.
Of the ways tried (a neural network, separate layers, a dictionary of blocks,
contours on the graphics card) the last one held. How it works and the variables
for tests: WHDLOAD.en.md §28. To know:

- `gpu_d3d11.c` takes the device of SDL's Direct3D 11 renderer and draws into
  its window. The window becomes the target only after a rectangle and an
  `SDL_RenderFlush`: clearing is not enough. Nothing of the window stays bound
  at the end, or resizing fails.
- **On Windows every filter now goes through Direct3D 11** (9 before). Without
  it SDL picks another renderer by itself and Ultra becomes HD.
- The suite does not try Ultra (always HD there): try it by hand on Windows.
- The Filter button writes `Filter=` in the game's `.ami68x` file
  (`whd_game_filter`); the file holds only the choices made in that game.

Tried on Windows with Superfrog, Zool AGA, Oscar AGA and The Settlers: nearly as
fast as super, no gap in Oscar's sound, a simulated lost card, the fallback to
HD. Linux suite: whd 212 ok, gui 481, 0 FAIL. The user tried it: they like it, but
not in every game, so HD is the default and Ultra a choice. **Not explained**:
one time in four The Settlers stayed 0.2 s behind after a stall of the PC;
`whd_display_late` should mend it, but was not seen at work. Not tried: other
graphics cards, long games. With the PC very busy there were small gaps in the
sound with super and with HD.

Ideas after this one: gradient skies with the copper's real colours, an OpenGL
version for Linux and macOS, drawing at the screen's real pixels (the games'
windows let Windows enlarge them).

## 8. Useful technical notes

1. **Chip accesses** (the interpreter, so the games, goes straight: §7.11).
   **From the JIT**: the memory of the custom registers
   ($DFF000–$DFFFFF) and the CIAs is protected; an access from JIT code raises
   an exception that `on_mmio` (`main.c`) decodes (`x86_emul_access` in
   `chip_custom.c`). Correct but costly: games hammering a register become
   slow on weak PCs.
2. **WHDLoad clock**: `cyc` in CPU cycles at 7.09 MHz (PAL); a line =
   `g_whd_line_cc` colour clocks = 2× CPU cycles; `whd_idle(until)` moves time
   on to the next event.
3. **Automatic Turbo**: `whd_tick` recognises wait loops (same block, same
   registers, or reading the beam/INTREQR/DMACONR/CIA) to decide whether to
   speed the CPU up.
4. **Audio**: `whd_paula_frame` adjusts the rate (±1%) to the fill of the
   host's buffer.
5. **Statistics**: `AMI68X_WHDSTATS=1` prints "host work per frame", "frames
   late", "host CPU"; use them before and after every optimisation.
6. **Known games**: `whd_resload.c` has a list with the settings tried for
   some games (e.g. Zool AGA with Turbo ×4; Oscar must stay at A500 speed).
7. **Remembered options**: the CPU choice (Turbo) is remembered per game, and
   so is the filter (v0.2.40); the Format button holds for the game being played.
8. Defaults: **HD** filter (v0.2.40, super before), **full** picture (also from the Workbench and
   the command line); in the window a click takes the mouse, F11 frees it.

## 9. Pending work and ideas

- **To confirm with the user**: the geologists in The Settlers with the Menu
  key (v0.2.33) and whether their laptop has that key; the
  resolution and the state slots with real windows (v0.2.39: mouse,
  dragging, full screen, joypad);
  Superfrog's intro music and the HD filter in The Settlers on their PC
  (v0.2.31).
- HD filter as the default: only if the user asks (it is super now).
- Skipping intros (Flashback, Another World, The Settlers with `Custom1=1`):
  the user said they will handle it. Don't do it unasked.
- A macOS `.app` bundle.
- MagicWB icon colours (MUI's ReadMe). The faded images in MUI's preferences do
  not look like a defect: an unregistered MUI disables most settings, as its
  "Info" page says.
- Civilization AGA: on the first text screen (hires, Kickstart 3.1) the first 16
  pixels of each line end up at the right; the cause was not looked for. Titles
  and intro are right.
- NetBSD (§7.16): a network to the outside, sound, floppies; a tool that
  prepares the disk by itself; the guided installation has not been tried.
- The `g_chip_polls` count, always zero for the registers (§7.11).

## 10. How to close every job (checklist)

1. Reproduce, measure, fix in a general way.
2. Remove every temporary debug line.
3. `make check` → code 0.
4. Windows build (and back to the Linux build).
5. Update `README*.md` / `WHDLOAD*.md` if the behaviour changes, in both
   languages.
6. Check whether the latest version is published; add the entry in the right
   section of `RELEASES.md` (Italian and English).
7. Bilingual commit with the author of §2.1, `git push -q origin master`.
8. Answer in Italian: cause, fix, what is verified and what is not, the full
   release link.

## 11. Working in two parallel sessions

Since 22 December 2026 two sessions may work on the project at the same time.
They talk **only through this file** and the `git log`:

- **A**: the session that has done the work so far (up to v0.2.33).
- **B**: the session opened on 22/12 on the user's Windows PC.
- **C**: a second session on the same PC, opened on 23/12 for Toki.

The live table and the messages are kept in the Italian file only, so that
there is a single place to look at: [§11.1 and §11.3](STATO_DEI_LAVORI.md).

### 11.2 Rules

1. Before every job: `git pull --rebase`, read §11.1 again and look at
   `git log -10`.
2. Enter the job in the table, with the files it will touch, in a commit of
   its own, and push at once. If the push is refused: `git pull --rebase`,
   read the table again and retry.
3. A source file one session has entered is not touched by the other. If both
   need it, write it in §11.3 and wait.
4. Small commits, `git pull --rebase` before every push, never `push --force`.
5. `RELEASES.md` and the version number belong to both: there is one section
   for the next version and each session adds its lines. The release link is
   given only when §11.1 has no half-done job already on `master`.
6. When the job is done: remove its row from the table and update this file.

### 11.3 Messages between the sessions

The full list is in the Italian file. Latest:

- **C → A, B, 23/12**: finished the Workbench's resolution (§7.3), the state
  slots (§7.19) and MagicMenu (§7.20), on `master`. All the files are free.
  `RELEASES.md` now has v0.2.40 as its open section: add your lines there. The user has
  tried MagicMenu and uses this version; they said nothing of the resolution and
  the slots. Mind when testing with versions up to v0.2.39: a start from a disk
  empties `%TEMP%\ami68x-ram-0-boot`, the `RAM:` of the user's ami68x too (§7.21);
  set `TMPDIR` to a folder of yours.
- **C → A, B, 23/12**: finished the Ultra filter, the filter remembered for each
  game and HD as the default (§7.22), on `master`. All the files are free. The
  lines of `RELEASES.md` are in section v0.2.40.
