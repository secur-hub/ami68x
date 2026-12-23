[Italiano](WHDLOAD.md) | **English**

# WHDLoad in ami68x: audit and design

Status: **done**. All the parts of the roadmap (section 7) are there, from
M1 to M8 and the ones after: games and demos installed with WHDLoad run
with `ami68x --whdload` or with a double click on their icon, with the
custom chips, the CIAs, audio, AGA, kickemu, smooth scrolling and the
window's bar that saves and loads the state (section 25). How to use it,
with screenshots: [README](README.en.md#whdload-games-and-demos).

This document started as an audit and a design: it compares ami68x's
architecture with what WHDLoad does and requires, and proposes how to get
there in small steps, each with its own tests. Sections 1-7 describe
ami68x as it was before starting; from section 8 on, each part done, with
its tests.

## 1. What ami68x is today (short answer)

ami68x is a **68k interpreter/translator with AmigaOS reimplemented
natively** (HLE). It is not a full hardware emulator, and it is not a mere
launcher:

- the 68000/68020 CPU (+FPU) runs in a pre-decoded instruction interpreter
  or in the x86-64 JIT (`src/cpu.c`, `src/translate.c`, `src/jit_x64.c`);
- exec, dos, graphics, intuition, gadtools, asl, datatypes, MUI... are
  written in C on the host: a program calling the libraries always finds
  them, and a call enters the host through a line-A opcode (`NATIVE(...)` in
  `src/os.c`);
- the Amiga hardware (Agnus, Denise, Paula, CIA, copper, blitter) **does not
  exist**: the `$DFF000` page only holds the two read-only identity
  registers, the rest of the hardware areas is unmapped, and a program that
  writes to the chips stops with a Guru that says so (`src/mem.c`,
  `src/main.c`).

Games installed with WHDLoad are almost all programs that **switch the
operating system off and drive the hardware directly**. For them ami68x's
strong point (the native operating system) is of no use, and what is
missing (the custom chips) is needed in full. That is the main conclusion of
this audit.

## 2. Sources checked

- The **WHDLoad_dev.lha** package (WHDLoad 20.1, 2026-10-13), downloaded from
  `https://whdload.de/whdload/WHDLoad_dev.lha`, 3,187,158 bytes, SHA-256
  `f43ca6e5abc228f37d561d3772aa0fa791e900a90a39a0e87b3f78711448d1f4`.
- Contents: `Include/whdload.i` (structures and constants), `whdmacros.i`,
  `Autodoc/whdload.doc` (3258 lines, every `resload_*` function),
  `Docs/en/*.html` (including `howto.html`), `Src/slave-examples/*.asm`
  (example Slaves), `Src/sources/whdload/kick13.s`, `kick31.s` (the
  "kickemu"), `Src/qa/` (WHDLoad's test suite: `QA.Slave`, `qa.asm`,
  `qa.pl`, data for the decrunchers), programs in `C/`.
- **The source of the WHDLoad core is not there**: `C/` only has the
  `WHDLoad` binary. Licence (`Docs/en/copy.html`): *"WHDLoad is copyright
  1995-2026 by Bert Jahn. All rights reserved. Commercial use is only allowed
  with an explicit, written permission by the author."* Only
  WHDLoadArchiveFS / WHDLoad.VFS is BSD-2 (Teemu Suutari).
- The example Slaves state `:Copyright. Public Domain`.

So ami68x **does not run and does not distribute the WHDLoad binary**. An
independent implementation of the documented behaviour (the Slave structure,
the `resload` functions) can be written, as other projects do. The includes
and the QA suite are downloaded at test time, with their SHA-256 checked,
and are not put in the repository, as is already done with vbcc and the NDK
from Aminet.

### The Slave structure, checked against the binaries

From `whdload.i` (lines 224-278): a single code hunk, starting with
`ws_Security` (4: `moveq #-1,d0` + `rts`), `ws_ID` (8: `"WHDLOADS"`),
`ws_Version` (UWORD, +12), `ws_Flags` (UWORD, +14), `ws_BaseMemSize` (ULONG,
+16), `ws_ExecInstall` (ULONG, +20, must be 0), `ws_GameLoader` (RPTR =
16-bit offset from the start, +24), `ws_CurrentDir` (+26), `ws_DontCache`
(+28); from version 4 `ws_keydebug`/`ws_keyexit` (+30/+31); from 8
`ws_ExpMem` (LONG, +32, negative = optional); from 10 `ws_name`, `ws_copy`,
`ws_info` (+36/+38/+40); from 16 `ws_kickname`, `ws_kicksize`, `ws_kickcrc`
(+42/+44/+48); from 17 `ws_config` (+50); from 20 `ws_MemConfig` (+52). I
read the package's `QA.Slave` and `readjoyport.slave` with these offsets:
names, BaseMem ($40000, $70000), ExpMem and exit key ($59 = F10) come out
right. The parser will only read the fields the Slave's `ws_Version`
provides.

### Calling conventions (autodoc, "WHDLoad/--Overview--")

- the `resload` base arrives in **A0** when WHDLoad calls `ws_GameLoader`;
- it is a "JMP tower", like a library base, but with a 4-byte stride
  (`STRUCTURE ResidentLoader` in `whdload.i`: `resload_Abort` at +4,
  `resload_LoadFile` at +8, ... up to `resload_ReadJoyPort`);
- parameters in registers, result in D0 (sometimes D1 too); **D0-D1/A0-A1
  are destroyed**, the others preserved; **the condition codes on return
  match D0.L**; some functions preserve every register (each one's NOTE says
  so);
- `resload_Abort` takes its parameters **from the stack** (`(a7)`, `4(a7)`,
  `8(a7)`) and does not return;
- file names are relative: no `/` at the start or end, no `//`, no `:`
  (enforced from WHDLoad 16.9);
- at start `$4` (ExecBase) holds `$f0000001`, so any access to the operating
  system fails at once (`howto.html`).

In ami68x a 4-byte tower slot per function is natural: each slot becomes a
line-A opcode (the native call ami68x already uses for the libraries) plus
`RTS`.

### The machine's state when the Slave starts

The autodoc describes it in full ("CONVENTIONS for ws_GameLoader"), and it is
what ami68x's WHDLoad mode will have to set up:

- CPU: **SR = $2000** (supervisor, interrupts enabled), **SSP =
  ws_BaseMemSize** (the end of BaseMem), **USP = SSP - $400**, A0 = resload
  base, the other registers random; VBR, CACR and the MMU registers belong to
  WHDLoad and the Slave must not touch them; the FPU is not initialised;
- BaseMem: `$0` = 0, `$4` = `$f0000001`, `$8-$3FF` = `$CCCCCCCC` (if the VBR
  is moved), from `$400` to the end `$CCCCCCCC`, and at `$1000` the long
  `$FFFFFFFE` (the copper's end-of-list instruction);
- ExpMem filled with `$DDDDDDDD`;
- chips: `dmacon` = 0, `intena` = 0, `cop1lc` = `cop2lc` = `$1000`, an AGA
  machine switched to OCS mode;
- CIAs: the values of ports, directions, timers (`$21ff` on CIA-A, `$ffff` on
  CIA-B), ICR and masks are listed one by one in the autodoc.

## 3. Audit: supported, partial, missing

| Component | Status | Where / notes |
|---|---|---|
| 68000/68020 CPU, integer | **supported** | `cpu.c`, JIT `jit_x64.c`, tested against Musashi |
| 68881/2 FPU | partial | `fpu.inc`, in doubles (not 80-bit) |
| Supervisor mode, SR, MOVEC VBR/CACR | **supported** | in the WHDLoad mode real SSP and USP (M4, §12) |
| Exceptions through vectors | **supported** | in the WHDLoad mode from the VBR table (§12) |
| Hardware interrupts (levels 1-6, autovectors) | **supported** | in the WHDLoad mode (§12, §13) |
| STOP | **supported** | time goes to the next event (§12, §13) |
| 24-bit addresses (68000) | **supported** | in the WHDLoad mode, for 68000 Slaves (§12) |
| Self-modifying code | **supported** | `smc_write`, in 256-byte pages |
| Memory map | **supported** | in the WHDLoad mode chip RAM is all the game's (BaseMem), ExpMem in fast RAM (§10, §20) |
| Custom registers `$DFF000` | **supported** | `chip_custom.c` (§13-§15) |
| CIA A/B (timers, keyboard, joystick, TOD) | **supported** | `whd_chips.c` (§13) |
| Copper, bitplanes, sprites, Denise | **supported** | `whd_display.c`, OCS/ECS and AGA, PAL, NTSC and 31 kHz (§14, §19, §21) |
| Blitter | **supported** | `chip_custom.c`, with its timing (§15) |
| Paula audio DMA | **supported** | `whd_paula.c` (§15, §18) |
| Floppy DMA/MFM | not needed | with WHDLoad the data comes through `resload_DiskLoad` |
| Hunk loader | **supported** | `hunk.c`, with bounds checks |
| Slave parser | **supported** (M1) | `whd_slave.c`, `ami68x --whdinfo` |
| `resload` tower and dispatcher | **supported** | `whd_resload.c` (§10) |
| Game files from the host | **supported** | only inside the data directory, in archives and disk images too (§10, §17) |
| Disk images | **supported** | `DiskLoad` from `disk.N`; games installed on ADF/HDF (§10, §17) |
| Decrunchers (RNC, Imploder, CrunchMania, TPWM) | **supported** | `decrunch.c` (§11) |
| Patch lists (`resload_Patch`) | **supported** | `whd_patch.c` (§10) |
| Host window, keyboard, mouse | **supported** | `display_sdl.c`: `disp_present`/`disp_present_rgb` suit one frame at a time |
| Quit (QuitKey) and restore | **supported** | QuitKey and DebugKey; the game runs in a process of its own (§13) |
| Kickstart / kickemu | **supported** | with the user's ROM: ExpMem at $200000 and a copy at the original address, without `.RTB` (§20) |
| AGA | **supported** | with `WHDLF_ReqAGA`, "AGA" in the Slave's name or the `AGA` option (§19) |

## 4. Proposed architecture

A WHDLoad game does **not** run inside the native Workbench: under WHDLoad
the operating system is off anyway. It becomes a **second mode of ami68x**,
in a process of its own:

```
ami68x --whdload Games/IK+/IK+.slave       (or an icon with Default Tool WHDLoad)
```

```
src/  (new files, next to the others)
  whd.h, whd_slave.c   Slave parser and validation, --whdinfo        (M1, done)
  whd_resload.c        resload tower (line-A + RTS) and dispatcher, call tracing
  whd_files.c          files and disk images, only inside the game's folder
  whd_patch.c          patch list engine (PLCMD_*), with a log of what changed
  whd_decrunch.c       RNC1/2, Imploder, CrunchMania, TPWM
  chip_custom.c        $DFF000 registers, DMACON, INTENA/INTREQ, blitter (already done, see 9); then interrupts to the CPU
  chip_cia.c           CIA A/B: timers, ICR, serial keyboard, joystick ports, TOD
  chip_copper.c, chip_denise.c   bitplanes, sprites, colours -> RGB frame per line
  chip_paula.c         audio DMA -> audio.c's mixer (the blitter lives in chip_custom.c)
  chip_frame.c         clock: PAL lines (313 x 227 colour clocks), CPU budget per line
```

Integration points in the existing code:

1. **`main.c`**: a `--whdload` option that does not start the native OS:
   clean chip RAM from `$0` to BaseMem, ExpMem in fast RAM, Slave and resload
   tower outside BaseMem, `$4 = $f0000001`, CPU in supervisor mode, jump to
   `ws_GameLoader` with A0 = resload base.
2. **`os.c`**: the line-A mechanism for native calls is used for the resload
   tower, with a table of its own.
3. **`mem.c`/`mem.h`**: in WHDLoad mode the `$DFF000` and `$BFD000-$BFEFFF`
   areas become I/O. Proposal: in WHDLoad mode the CPU uses the interpreter
   (not the JIT), with loads and stores that check the address. An A500 runs
   about 1 million instructions per second; ami68x's interpreter runs
   hundreds of millions, so the JIT is not needed here, at least at first.
4. **`cpu.c`**: real SSP/USP, interrupts with the IPL mask and autovectors
   from the VBR, STOP that waits for an interrupt, exceptions through the
   vector table (and the Slave's `WHDLF_Emul*` flags), 24-bit addresses as an
   option.
5. **`display_sdl.c`**: one RGB frame per field (50 Hz) with
   `disp_present_rgb`; the SDL keyboard becomes raw codes on CIA-A.
6. **Native Workbench**: an icon with Default Tool `WHDLoad` and the
   `SLAVE=` tooltype starts a new `ami68x --whdload` process, so the game
   does not touch the Workbench session.

Quitting: the `ws_keyexit` key (or one the user picks) and closing the window
do what `resload_Abort` does: the process ends and closes files, audio and
the window. Nothing is left to restore, since the Workbench was never
touched.

## 5. First milestone: the resload functions needed

First test case: **the official QA suite** (`Src/qa/QA.Slave`). Each test is
chosen with Custom1 (`resload_Control`, `WHDLTAG_CUSTOM1_GET`) and ends with
`resload_Abort` and a `TDREASON_*` code; the expected result is written in
`qa.asm` next to each test (the `TAB` table). Many tests are about the MMU,
caches and chip "snooping" and will be marked not applicable at first; the
ones about files, patches, CRC and decrunching can be used right away,
without custom chips.

| Function | Uses in QA | Milestone |
|---|---|---|
| `resload_Abort` | end of every test | M2 |
| `resload_Control` (CUSTOM1-5, versions) | picks the test | M2 |
| `resload_LoadFile`, `LoadFileOffset`, `GetFileSize` | 12 / 28 / 5 | M2 |
| `resload_SaveFile`, `SaveFileOffset`, `DeleteFile` | 5 / 6 / 8 | M2 |
| `resload_Examine`, `ExNext`, `ListFiles` | 3 | M2 |
| `resload_CRC16` | 16 | M2 |
| `resload_Patch`, `PatchSeg` | 27 / 2 | M2 |
| `resload_Relocate` | 2 | M2 |
| `resload_FlushCache`, `SetCACR`, `SetCPU`, `Delay` | 5 / - / - / 1 | M2 (no effect, or nearly) |
| `resload_DiskLoad`, `DiskLoadDev` | 1 | M2 |
| `resload_Decrunch`, `LoadFileDecrunch`, `GetFileSizeDec` | 5 / 3 / 1 | M3 |
| `resload_Protect*`, `ProtectSMC` | 30+ | after M8 (§18, with the host's pages) |
| `resload_VSNPrintF`, `Log` | - | M2 |
| `resload_ReadJoyPort` | 1 | M5 |
| `resload_LoadKick`, `Delta`, `GetCustom` | - | after M8 (§20, §21); `GetCustom` M2 |

Each function is written from its autodoc entry (input and output
registers, destroyed registers, errors, NOTE). **A function that is not
implemented never pretends to succeed**: it stops the game with a message
naming the missing function, as ami68x does with the libraries.

## 6. Risks

- **Timing.** Many games wait for a raster line, for the blitter to be free
  or for a CIA timer. ami68x does not count cycles. Proposal: an instruction
  budget per line, adjustable; games that depend on exact cycles (raster
  effects, blitter/CPU contention) will need more. This is the biggest risk.
- **Size of the work.** Milestones M4-M7 are, in practice, an OCS/ECS
  chipset emulator (copper, bitplanes, sprites, blitter, Paula, CIA). That is
  the part that makes games run, and it is much bigger than the WHDLoad part
  proper.
- **High address byte** (24-bit 68000): needs chip RAM aliases every 16 MB,
  or a mask in the interpreter.
- **Exception frames**: choosing 68000 (no format word) or 68020 (format
  word) changes the stack; WHDLoad runs on both. We start with 68020, as
  ami68x does today.
- **Licences.** The WHDLoad binary is neither run nor distributed. Slaves
  belong to the install authors; game data and Kickstart ROMs are provided by
  the user. The repository only gets our own code and tests that download the
  official DEV package checking its SHA-256.
- **Security.** Game code runs in the guest space; on the host only files
  inside the game's folder are read and written, with validated names (no
  `..`, leading `/`, `:`); a `SaveFile` cannot get out of there. A malformed
  Slave is refused before any of its code runs.
- **MMU functions** (`resload_Protect*`): without an MMU they must be checked
  on every access; done after M8 with the host's pages, which are the MMU
  (§18).
- **Kickemu**: games that ask for `kick13`/`kick31` want an original ROM;
  ami68x cannot provide one.

## 7. Roadmap in small commits

| | Content | Tests |
|---|---|---|
| **M1** ✅ | `whd_slave.c`: parser and validation; `ami68x --whdinfo Game.slave` prints version, flags, BaseMem, ExpMem, entry point, names, keys | `QA.Slave` and `readjoyport.slave` from the DEV package; truncated files, wrong ID, offsets outside the file, absurd BaseMem, several hunks, relocations |
| **M2** ✅ | `--whdload` mode without chips: memory, resload tower, dispatcher with tracing (`AMI68X_WHDTRACE`), the functions in the table above | QA tests for files, patches, CRC16, Relocate, Examine; results checked against the expected ones in `qa.asm` |
| **M3** ✅ | decrunchers: RNC1/RNC2 (old and new), Imploder (`IMP!`, `ATN!`), TPWM, Crunch-Mania (`CrM!`/`CrM2`, also "sampled") | the QA suite's `good.*`, `bad.*`, `100.*`, `alien.*` files |
| **M4** ✅ | CPU: SSP/USP, interrupts and autovectors, STOP, trace, exceptions through the table, `WHDLF_Emul*` flags, NoVBRMove, access faults, FullChip (§12) | `tests/whd/cpu.s`; QA tests 3020, 3032-3034, 3051-3053 |
| **M5** ✅ | emulated clock, 50 Hz VBL, beam, CIAs (timers, TOD, ICR, serial port), keyboard, QuitKey/DebugKey, `Delay` with interrupts, `ReadJoyPort` (§13) | `tests/whd/chips.s`; QA test 7000 |
| **M6** ✅ | copper, bitplanes (lowres/hires, 1-6 planes, EHB, HAM, dual playfield), sprites, SDL frame, ECS identity (§14) | `tests/whd/display.s` photographed and checked pixel by pixel |
| **M7** ✅ | blitter timing (`BBUSY`, the `BLIT` interrupt), Paula audio DMA, joystick, gamepad and mouse (§15) | `tests/whd/blitpaula.s`; the WAV measured |
| **M8** ✅ | real demos from Aminet; the 68000's cycles; compatibility matrix; `WHDLoad` icons from the Workbench and the Shell (§16) | `blitpaula.s` measures the cycles; an icon with tool types started from the host, the Workbench and the Shell |
| after M8 ✅ | `Data=` as an LhA/Zip archive; games installed on disk images (§17) | QA tests 6300-6448, 6600, 6610; an HDF from `tools/mkadf.py` |
| after M8 ✅ | `resload_Protect*` and `ProtectSMC` with the host's pages; `ADKCON` modulation and the LED's filter (§18) | `tests/whd/protect.s`; `tests/whd/audio.s` with the WAV measured |
| after M8 ✅ | AGA: 8 planes, `FMODE`, the 24-bit palette, HAM8, 4+4-plane dual playfield, wide sprites and their banks (§19) | `tests/whd/aga.s`; `display.s` again on AGA |
| after M8 ✅ | kickemu: the user's Kickstart from `DEVS:Kickstarts`, at the ROM's address; `resload_LoadKick` (§20) | `tests/whd/kick.s` on images from `tests/whdkick.py` (not a Kickstart) |
| after M8 ✅ | `resload_Delta`; the NTSC machine and `BEAMCON0`'s `PAL` bit; the 31 kHz modes; scan doubling and the sprites in the border; the CD32 pad (§21) | `tests/whd/delta.s`, `ntsc.s`, `vga.s`, `scan.s`, `cd32pad.s` |
| after M8 ✅ | the `d` bit of host files (extended attribute or NTFS stream); the write cache with `FCFLUSH`; the shadow memory's borders (§22) | QA tests 5611-5634, 5710-5726; `tests/vbcc/protezione.c` |
| after M8 ✅ | `AMI68X_WHDSTATS`: speed, late frames, audio latency and gaps; audio without gaps (prefill and a rate that follows the card) (§23) | `display.s` with `AMI68X_WHDSTATS=1`; games and demos measured by hand |
| after M8 ✅ | smooth scrolling: vsync, the emulation locked to a 50/100 Hz display, 50 Hz full screen (`F12`, `Alt+Return`, `FullScreen`), `Blend` on 60 Hz displays, precise waits on Windows (§24) | `display.s` on simulated displays at 50, 100 and 60 Hz, with and without `Blend` |
| after M8 ✅ | the window's toolbar: save and load the state, full screen (§25) | `tests/whd/state.s`: a state saved and loaded in another run |
| after M8 ✅ | `Turbo`: the 68000 2 to 8 times as fast, the chips at their time; `Turbo=Auto` only when the game is late; a button on the bar, the choice remembered for each game (§26) | `tests/whd/turbo.s`: the turns of a loop in 10 frames |
| after M8 ✅ | `SteadyColors`: the picture does not pulse with the pointer's colour (Monkey Island); a button on the bar, the choice remembered for each game (§27) | `tests/whd/steady.s`: the picture and the sprite at frame 50 |
| after M8 ✅ | filters (HD, ultra, super, sharp, CRT, smooth, soft) and fit (frame, zoomed on the game's picture, stretched); two buttons on the bar for the game being played, the default in the settings (§28) | `steady.s` with the options and `whdload.prefs`; Cannon Fodder CD32 and Oscar at 1920 x 1080 by hand |
| later | JIT in WHDLoad mode: not for now, see below | |

The JIT in WHDLoad mode would not make games faster: emulated time is
counted in 68000 cycles (§16), so the game runs at the same speed with the
interpreter and with the JIT; the JIT would only use less of the host's
CPU. In exchange it would lose what the interpreter gives for each
instruction: the `resload_Protect*` areas (§18), checked self-modifying
code, the exact PC of access faults, trace. The interpreter runs about
10 times faster than real time (Captured Dreams: 8000 frames, 160 seconds
of Amiga, in 16 seconds with `AMI68X_WHDFAST=1`), so the interpreter
stays.

M1-M3 need no custom chips and already give a tested subsystem. M4-M7 are
the bulk. I propose starting with M1.

## 8. M1: the Slave read and checked

```
ami68x --whdinfo Games/Powder/Powder.Slave
```

prints what the Slave asks for, without running any of it: structure
version, flags with their names, BaseMem, entry point, data sub-directory,
exit key (with the key's name), required or optional ExpMem, name,
copyright, information, the Kickstarts (also the table of several
Kickstarts with `ws_kickcrc` = -1), the configuration for the start-up
window and the alternative memory configurations (`ws_MemConfig`).
Exit code: 0 valid Slave, 5 valid but for a newer WHDLoad (further fields
are not read, and it will not be startable), 10 not a valid Slave (the
message says why), 20 unreadable file. Messages are in Italian or English
depending on the system language (`AMI68X_LANG`).

Checks (section 2 and the autodoc): one code hunk only; no relocations
(empty blocks allowed); symbol and debug hunks ignored; `WHDLOADS`; a
structure as long as `ws_Version` asks; BaseMem a multiple of `$1000` from
`$2000` to `$200000`; ExpMem a multiple of `$1000`, 256 MB at most;
`ws_ExecInstall` = 0; an even entry point, inside the code, after the
structure; every RPTR inside the Slave and every string 0-terminated within
4096 bytes; a relative `ws_CurrentDir` (no `:`, leading `/`, `//`, `..`);
Kickstart names without a path and a plausible size; `ws_MemConfig` with the
same rules as BaseMem/ExpMem. The `ws_config` syntax is checked against the
autodoc's EBNF, but an error there is only a warning, as in WHDLoad 20.1.

Tests (`tests/run_whd.sh`, part of `make check`):

- 76 cases: Slaves built by the test byte by byte (`tests/whdslaves.py`),
  valid ones for every structure version (1-20, and 21 = newer) and
  malformed ones in every way listed above, each with its exit code and its
  message; one case checks the Italian messages;
- the three real Slaves of the official DEV package (`QA.Slave`,
  `QADC.Slave`, `readjoyport.slave`), downloaded from whdload.de with their
  SHA-256 checked and extracted with ami68x's LhA reader; if the package
  changes version the test is skipped, not failed.

Also tried by hand on 17 Slaves of real games from whdload.de's installs
(versions 17-21, with Kickstart tables, `ws_config` and `ws_MemConfig`), and
with 300,000 randomly damaged Slaves under AddressSanitizer and UBSan: no
read outside the file.

## 9. Before the chips: registers and the blitter for Deluxe Paint IV

Deluxe Paint IV, a system-friendly program, writes to `DMACON` and drives
the blitter itself. For it `src/chip_custom.c` already provides part of M5
and M7:

- the `$DFF000` page stays unmapped; the fault of an access is handled by
  carrying out the x86 instruction (a load or store from the JIT or the
  interpreter) on the registers, then skipping it: no single-stepping and no
  changes to the JIT. On Linux and macOS in the `SIGSEGV`/`SIGBUS` handler,
  on Windows in the vectored one. Since v0.2.34 the interpreter (so the whole
  WHDLoad mode) does not go through the fault any more: `cpu.c` knows the
  addresses of the chips and the CIAs and goes straight to the registers
  (`g_mmio`, `mmio_direct` in `src/main.c`); `AMI68X_CHIPTRAP=1` brings the
  fault back, to compare;
- readable registers (`DMACONR` with `BZERO`, `VPOSR`/`VHPOSR` from the host
  clock, `INTENAR`, `INTREQR`, `ADKCONR`, chip IDs, `POTGOR`, `SERDATR`);
  the others keep what is written to them;
- a complete synchronous blitter: area (four channels, shifts, masks,
  descending, fill) and lines, on memory or on a screen's pixels.

Tests: `tests/amiga/chiptest.c` (20 checks, with the JIT and with the
interpreter, in `make check`). WHDLoad still needs interrupts to the CPU,
the CIAs, the copper, Denise and Paula, and a blitter that takes the right
time (`BBUSY`) when games wait for it.

## 10. M2: the `--whdload` mode and the resload functions

```
ami68x --whdload Games/Game/Game.Slave [Data=dir] [Custom1=n] [ButtonWait] ...
```

loads the Slave as WHDLoad would and runs its code, with the resload
functions written in C. There are no chips yet (no screen, sound or
interrupts): it is enough for Slaves that load, check and patch files and
code, and it is the base for the next milestones.

**Memory.** BaseMem is the chip RAM at 0 (the first 2 MB of ami68x's map),
filled as WHDLoad does: `$CCCCCCCC`, with `$0` = 0, `$4` = `$F0000001` and
`$1000` = `$FFFFFFFE`; with `WHDLF_ClearMem` it is all 0. The Slave is in
fast RAM at `$40002000`, the resload tower at `$40000000` (4 bytes per
function: a line-A opcode and an `RTS`), the private data (start time, key
table) at `$40000400`. ExpMem follows the Slave after `$10000` empty bytes,
is filled with `$DDDDDDDD`, and its address is written to `ws_ExpMem`. The
CIAs at `$BFD000` are plain memory. The CPU starts in supervisor mode (SR
`$2000`), with SSP at the top of BaseMem, USP `$400` lower, A0 = the resload
tower and the other registers set to recognisable values (`$D0D0D0D0`...,
`$A0A0A0A0`...). Only the interpreter runs: the JIT is not needed until
real games run.

**Functions done:** Abort, LoadFile, SaveFile, SetCACR, ListFiles,
FlushCache, GetFileSize, DiskLoad (`disk.N` in the data directory),
DiskLoadDev (no drive: error 29), CRC16, Control (all tags, with
`TAG_IGNORE`/`MORE`/`SKIP`), SaveFileOffset, LoadFileOffset, Relocate
(CODE/DATA/BSS, RELOC32, RELOC32SHORT, DREL32, NAME, DEBUG and SYMBOL hunks,
and the CHIPPTR, FASTPTR, ALIGN and LOADSEG tags), Delay, DeleteFile,
SetCPU, Patch and PatchSeg (all PLCMD commands 0 to 62, with nested
IF/ELSE/ENDIF), Examine, ExNext, GetCustom, VSNPrintF, Log. Every argument
in memory is checked as WHDLoad does (areas outside memory, areas written
over the stack, invalid file names), with the same exit reasons and the
same messages. Files are looked up ignoring case; Amiga protection is
emulated with the host permissions. Examine and ExNext write the
FileInfoBlock up to `fib_Reserved` (228 bytes) and leave the 32 reserved
bytes alone, as WHDLoad does: kickemu's filesystem (`kickfs.s`) keeps the
open file's position and cache right there.
With M3 (§11) also Decrunch, LoadFileDecrunch and GetFileSizeDec.
Not yet: ReadJoyPort (M5),
the Protect* functions (they need the MMU: they came after M8, §18), LoadKick (§20) and Delta (§21). A Slave
that calls them stops with a message that says in which milestone they
will come.

**Options** (like WHDLoad's, case does not matter): `Slave=` (or the first
argument), `Data=` (relative to the Slave's directory; without it,
`ws_CurrentDir` or the Slave's directory), `Custom=`, `Custom1=`...`Custom5=`
(decimal, `$hex` or `0x`), `ButtonWait`, `PreLoad`, `NoFileCache`,
`NoWriteCache`, `FileLog`, `SavePath=` (written files go there and not to
the data; `T:` is the host's temporary directory) and `SaveDir=`. `NoReq`,
`NoNetwork` and `SplashDelay` are accepted and ignored. With M4 and M5 also
`NoVBRMove`, `FullChip` (§12) and `QuitKey=` (§13), with M7 `JoyKeys`
and `NoJoyKeys` (§15), then `AGA` and `ECS` (§19), `FullScreen` and `Blend` (§24), `Turbo`, `Turbo=Auto` and `NoTurbo` (§26), `SteadyColors` and `NoSteadyColors` (§27), `Filter=` and `Fit=` (§28), `Resume=` (§25). The Kickstart images: `AMI68X_KICKSTARTS` (§20).

**Exit code**, the same as WHDLoad's QA suite uses: 0 for `TDREASON_OK`,
100 + the reason for any other `resload_Abort` (for example 143 =
`TDREASON_FAILMSG`, 121 = `TDREASON_ILLEGALARGS`), 20 if ami68x stops
(function not done yet, illegal instruction, Slave refused). With
`AMI68X_WHDTRACE=1` every resload call is printed on stderr with its
arguments and result, and the file name for the functions that take one.

Tests (`tests/run_whd.sh`, inside `make check`):

- the official QA suite from the DEV package (`QA.Slave` and `qa.asm`,
  downloaded from whdload.de with the SHA-256 checked and never included in
  the repository): `tests/whdqa.py` reads the tests in `qa.asm` as `qa.pl`
  does and checks the exit reason and the expected message of each one.
  Result with M2: 112 tests passed, 0 failed; 212 skipped, each with its milestone or
  reason (decrunchers M3, FullChip and exceptions M4, interrupts M5, archives
  as the data directory, WHDLoad's shadow memory and the `d` bit, which have
  no equivalent on the host);
- `tests/whd/prova.s`, our own Slave (assembled with vasm if vbcc was
  downloaded for the tests) that checks registers and memory at start,
  Control, CRC16, VSNPrintF, files (save, load, offsets, listing,
  Examine/ExNext, delete, IoErr), DiskLoad, Relocate with LOADSEG and ALIGN
  into ExpMem, PatchSeg and Log; and that a failed check becomes
  `TDREASON_FAILMSG`.

As a check on the tests, a deliberate mutation (the CRC16 polynomial
changed) makes the matching QA test fail.

## 11. M3: the decrunchers

`resload_Decrunch`, `resload_LoadFileDecrunch` and `resload_GetFileSizeDec`
recognize and unpack the formats WHDLoad knows:

| Format | ID | Checks |
|---|---|---|
| Rob Northen RNC1, old and new | `RNC` 1 | CRC of packed and unpacked data (new) |
| Rob Northen RNC2 | `RNC` 2 | CRC of packed and unpacked data |
| Imploder and clones | `IMP!`, `ATN!` | header checksum |
| TPWM | `TPWM` | |
| Crunch-Mania, normal and "sampled" (delta) | `CrM!`, `CrM2`, `Crm!`, `Crm2` | |

For all of them, the stream must end exactly at the unpacked size written
in the header. As WHDLoad does: data that is not packed leaves memory as it
is and gives 0; packed but damaged data stops the Slave with
`TDREASON_DECRUNCH` (exit code 130) and a message naming the format and the
file. Data is unpacked into a host buffer and then copied, so source and
destination may overlap in any way (`Decrunch` in place, as almost every
Slave does).

The algorithms (`src/decrunch.c`) are ported to C from Teemu Suutari's
[ancient](https://github.com/temisu/ancient) library, 2-clause BSD
license: the license text is at the top of the file.

Tests:

- the QA suite: the tests of the `good.*`, `bad.*`, `100.*` and `alien.*`
  files now pass (249 passed, 0 failed; 75 deferred to M4/M5 or without an
  equivalent, plus LhA/Zip archives as the data directory, which are left
  for later);
- `tests/whd/prova.s`: a TPWM file generated by the test (`GetFileSizeDec`,
  `LoadFileDecrunch`, in-place `Decrunch`, `Decrunch` of unpacked data) and
  an RNC1 file with a wrong CRC, which must stop the Slave;
- all 25 sample files of the suite unpacked and compared with the
  originals; 39,000 randomly damaged files run under AddressSanitizer and
  UBSan with no errors and no leaks.

As a check on the tests, a deliberate mutation (the Imploder checksum
changed) makes 16 QA tests fail.

## 12. M4: the CPU as WHDLoad leaves it

Code: `src/whd_cpu.c`, with hooks in `src/cpu.c` (`g_exc_hook`,
`cpu_frame`), `src/translate.c` (`g_run_hook`, before each block) and
`src/main.c` (`g_fault_hook`). Outside `--whdload` mode the hooks are empty
and ami68x behaves as before.

**Exceptions.** As WHDLoad does, moving the vector table with the VBR
(unless `NoVBRMove`): the Slave sees VBR = 0 and its table at `$0` of
BaseMem, but an exception reaches its handler only when WHDLoad lets it
through:

| Exception | Vector | To the Slave's handler |
|---|---|---|
| interrupts (autovectors, levels 1-7) | 25-31 | always |
| trace | 9 | always (Copylock and the like use it) |
| `TRAP #n` | 32-47 | with `WHDLF_EmulTrap` |
| illegal instruction | 4 | with `WHDLF_EmulIllegal` |
| division by zero | 5 | with `WHDLF_EmulDivZero`; with `WHDLF_NoDivZero` it is ignored |
| `CHK`, `CHK2` | 6 | with `WHDLF_EmulChk` |
| `TRAPV`, `TRAPcc` | 7 | with `WHDLF_EmulTrapV` |
| privilege violation | 8 | with `WHDLF_EmulPriv` |
| line-A, line-F | 10, 11 | with `WHDLF_EmulLineA`, `WHDLF_EmulLineF` |
| bus error, address error | 2, 3 | never |

With the `NoVBRMove` option all of them go to the table, except bus and
address errors. The others stop the program with `TDREASON_EXCEPTION`
(exit code 103) and a message saying which exception, where and, if the
vector is not code, what it holds. The frames are a 68020's: format 0, and
format 2 (with the instruction's address) for `CHK`, `TRAPV`/`TRAPcc`,
division by zero and trace; `RTE` knows both. In user mode the privileged
instructions (`MOVE` to SR, `ANDI`/`ORI`/`EORI` to SR, `MOVE USP`, `MOVEC`,
`RTE`, `STOP`, `RESET`) cause a privilege violation; `MOVE` from SR does
not, because WHDLoad emulates it as on a 68000 (QA test 4900). An odd PC
is an address error.

**Interrupts and STOP.** Before each block the level INTENA/INTREQ ask
for is compared with SR's mask; if higher (or 7) the autovector is taken,
with the mask raised to that level. A write to INTENA/INTREQ or to SR ends
the block, so the interrupt comes right after the instruction, as on the
real machine. `STOP` loads SR and waits for an interrupt (with M5, time
jumps to the next event); a `STOP` that no interrupt can wake (INTENA off,
no source enabled) stops ami68x with a message.

**Access faults.** As under WHDLoad with the MMU, only the Slave's memory
is accessible: BaseMem, ExpMem, the Slave, the resload tower, the custom
chips and the CIAs. Chip RAM past BaseMem, the Zorro II space and the gaps
in fast RAM are not mapped: a read or write there stops the program with
`TDREASON_ACCESSFAULT` (exit code 124) and WHDLoad's message, for example
`Word Read from $FFFFFFFF`, with the instruction that did it. Code may run
only in BaseMem, ExpMem, the Slave and the tower; a jump elsewhere is an
"Instruction stream" access fault. The `WHDLTAG_CBAF_SET` callback is not
called yet.

**FullChip.** With the `FullChip` option the chip RAM past BaseMem is
accessible, filled with a known pattern and checked at the end, however
the program ends: if it changed (the blitter writing past BaseMem, for
example) the result is `TDREASON_FULLCHIP` with the first and last changed
addresses.

**24-bit.** Not emulated, and not needed: WHDLoad on a 68020 or better
already uses 32-bit addresses, and games that kept data in the top byte of
addresses are fixed by their Slaves.

Tests:

- the QA suite: tests 3020 (address error), 3032-3034 (access faults at
  `$FFFFFFFF` and `$FFFFFFFD`) and 3051-3053 (FullChip) now pass too: 256
  passed, 0 failed, 68 deferred (chip interrupts M5, archives as the data
  directory, WHDLoad's shadow memory and the `d` bit);
- `tests/whd/cpu.s`, our own Slave: `TRAP`, a privilege violation in user
  mode, division by zero, `CHK`, `TRAPV`, line-A and `ILLEGAL` with their
  frames; trace over one instruction; the level 1 (SOFT) interrupt held
  back by the mask and taken when it drops; `STOP` woken by the interrupt.
  With `Custom1` from 1 to 6, the cases that must stop it: line-F without
  `WHDLF_EmulLineF`, a read of `$F80000`, an interrupt with an
  uninitialized vector, `STOP` with no interrupt, line-F with `NoVBRMove`
  (which reaches the handler instead), a write past BaseMem.

As a check on the tests, a deliberate mutation (division by zero with a
format 0 frame) makes `cpu.s` fail. The new protections also found a bug in
one of our tests: `prova.s` released 4 bytes of stack too many, and
`resload_Control`/`resload_Relocate` read the ti_Data of `TAG_DONE`, which
may lie past the end of memory (they no longer read it, as AmigaOS does not).

## 13. M5: the clock, the VBL, the CIAs and the keyboard

Code: `src/whd_chips.c`; the CIA registers go through the same handler as
the custom chip accesses (`chip_mmio_x86`), since their page is not mapped.

**The clock.** The emulated time is the cycles of a 7.09 MHz PAL 68000
spent by the instructions run, taken from the 68000 manual's tables (from
M8, §16; before, a fixed 8 cycles per instruction). When the CPU is
stopped (`STOP`) or WHDLoad waits (`resload_Delay`) time jumps at once to
the next event. At every frame the emulated time is kept in step with the
host's clock: a frame lasts 20 real ms (with `AMI68X_WHDFAST=1`, for tests,
no waiting); if the host falls behind by more than 200 ms it does not try
to catch up.

**From the time:** the beam (`VPOSR`/`VHPOSR`, 313 lines of 227 colour
clocks), the vertical blank interrupt (`VERTB`) at the start of each frame
and the two 8520 CIAs:

- timers A and B, one-shot (started by writing the high byte) or
  continuous, `LOAD`, B also counting A's underflows;
- the TOD counters (CIA-A frames, CIA-B lines), with the read latch, the
  stop on write and the alarm;
- the ICR (cleared on read; mask with SET/CLR) and their interrupts: CIA-A
  on level 2 (`PORTS`), CIA-B on level 6 (`EXTER`);
- CIA-A's port A: the fire buttons (not pressed) and the disk signals (no
  disk).

**The keyboard.** A key reaches CIA-A's serial register as the Amiga
keyboard sends it (rotated and inverted), with the SP interrupt; the next
one waits for the program's handshake (`SPMODE` in CRA) or 10 ms. The quit
key (`ws_keyexit` or the `QuitKey=` option, F10 if neither) ends the
program as WHDLoad does, the debug key (`ws_keydebug`) with
`TDREASON_DEBUG`; with `NoVBRMove` WHDLoad does not see them and the Slave
must handle them. Keys come from the window (M6, §14) and, for tests,
from `AMI68X_WHDKEYS="frame:code,..."` (a code with bit 7 set is a key
going up).

**resload.** `Delay` waits its tenths of a second on the emulated time, or
until a key or button goes down, while the program's interrupts go on:
inside an interrupt `ReadJoyPort` may be called, any other resload
function gives `TDREASON_RESLOADTWICE`. `ReadJoyPort` gives a joystick (or
a mouse with `RJPF_WANTMOUSE`) on ports 0-3 and writes `POTGO = $FF00`; a
port that does not exist gives `TDREASON_ILLEGALARGS`. Joystick and mouse
are connected with M7 (§15).

Tests:

- the QA suite: test 7000 (a bad `ReadJoyPort` from a VBL interrupt during
  `Delay`) now passes too: 257 passed, 0 failed, 67 deferred (archives as
  the data directory, WHDLoad's shadow memory and the `d` bit);
- `tests/whd/chips.s`, our own Slave: the beam moving; CIA-A timer A
  one-shot, read from the ICR, stopping by itself; five VBL interrupts with
  `STOP` and CIA-A's TOD counting them; CIA-B timer B continuous with the
  level 6 interrupt; Esc down and up from the keyboard with the handshake;
  `Delay(2)` lasting 10 frames while the VBL goes on; `ReadJoyPort`. With
  `Custom1`: F10 ends it, and with `QuitKey=$45` Esc ends it and F10 does
  not; a resload function from an interrupt during `Delay` gives
  `RESLOADTWICE`; Help (`ws_keydebug`) gives `TDREASON_DEBUG`.

As a check on the tests, a deliberate mutation (the one-shot timer that
does not stop) makes `chips.s` fail.

## 14. M6: the picture (copper, bitplanes, sprites)

Code: `src/whd_display.c`. Line by line, as the emulated clock passes them
(313 lines of 227 colour clocks), then the frame in an SDL window.

**The machine.** ami68x shows itself as an ECS PAL Amiga: ECS Agnus
(`VPOSR` with id $20 and the LOF bit), ECS Denise (`DENISEID` = $FC),
`WHDLTAG_CHIPREVBITS_GET` = 3. A Slave that asks for AGA (`WHDLF_ReqAGA`)
used to stop with `TDREASON_REQAGA`, as on an A500 with WHDLoad; now it
finds the AGA chips (§19).

**The copper.** `MOVE` (4 colour clocks each; registers below $40 never,
$40-$7E only with `CDANG` in `COPCON`: otherwise the copper stops, as on
the chip), `WAIT` and `SKIP` on the beam position with their masks (the
vertical position compared on 8 bits, bit 7 always compared),
`COPJMP1`/`COPJMP2` from the list or from the CPU. It starts again from
`COP1LC` at every frame. A colour changed in the middle of a line counts
from that position. The bitplane pointers, `BPLCONx`, the modulos and
`DDFSTRT`/`DDFSTOP` written after the line's fetch is over count from the
next line, as on the chip (The Settlers changes them so at the end of a
line: before, the planes came out shifted and the colours wrong).

**The copper's cycles.** The copper reads on odd colour clocks; during
the bitplane fetch (from `DDFSTRT` to its end, on the window's lines) the
planes take some of them: in the fetch unit (lowres 8 clocks: planes 8 4
6 2 7 3 5 1; hires 4: 4 2 3 1; super hires 2: 2 1) the unit's even ones,
that is planes 5, 6, 7, 8 in lowres, 3 and 4 in hires, 2 in super hires;
with `FMODE` the unit sits at the start of a block 2 or 4 times as long
(`cop_slot` in `src/whd_display.c`). With 5 lowres planes a `MOVE` costs
5.3 clocks on average instead of 4. Superfrog counts on it: on line 255
it waits for line 307 with `WAIT $33DF`, and that `WAIT` is read only once
line 256 has started; with the copper always at 4 clocks it was read on
line 255, the wait ended at once and the ground at the bottom showed the
sky and the top of the level.

**Bitplanes.** Between the first and last line of the window (`DIWSTRT`,
`DIWSTOP`), from `DDFSTRT` to `DDFSTOP`, lowres or hires, 1 to 6 planes,
then the modulos (`BPL1MOD` for odd planes, `BPL2MOD` for even ones).
Denise: `BPLCON1` scrolling for each playfield, the horizontal window, 32
colours, extra half-brite (6 planes), HAM (6 planes), dual playfield with
`PF2PRI`, interlace (`LACE`) with long and short frames.

**Sprites.** DMA from line $19: the control words, then two data words a
line between `VSTART` and `VSTOP`, then the next control words; sprites
written by the CPU too (`SPRxDATA` turns one on, `SPRxCTL` off). Pairs have
colours 16+4n, attached ones 15 colours; priorities against the playfields
come from `BPLCON2`.

**The window.** The frame shown covers lines $1C to $137 and lowres
positions $70 to $1CF (352 x 284, a little overscan around the classic
320 x 256), in hires pixels and two host rows a line: 704 x 568. The
window's keys go to the emulated keyboard (§13); closing it ends the
program like the quit key. Without a display, or with
`AMI68X_WHDNODISP=1`, it goes on without a window; for tests
`AMI68X_WHDSHOT="frame:file.bmp"` saves one frame.

Still missing: the blitter with real timing and Paula (M7), DMA
contention between bitplanes, sprites and the CPU (the CPU does not slow
down), collisions (`CLXDAT`), ECS scrolling and windows beyond OCS limits
(`DIWHIGH`, productivity/superhires modes).

Tests:

- the QA suite: 257 passed, 0 failed, 67 deferred, as with M5;
- `tests/whd/display.s`, our own Slave which the test photographs at frame
  50, checking pixels (`tests/bmppix.py`): 2-plane lowres with the window
  and the data fetch, a sprite in front of the playfield, the copper
  changing the background colour at one line and in the middle of another;
  with `Custom1` extra half-brite, dual playfield with playfield 2 in front,
  and HAM.

As a check on the tests, a deliberate mutation (a copper `WAIT` that does
not wait) makes `display.s` fail.

## 15. M7: blitter, audio and ports

Code: the blitter's timing in `src/whd_chips.c` (the blitter itself is
`src/chip_custom.c`'s, §9), Paula in `src/whd_paula.c`, joystick and mouse
in `src/whd_input.c`.

**The blitter.** The data are there as soon as `BLTSIZE` (or `BLTSIZH`) is
written, but the blit lasts as long as on the chip: memory cycles a word by
the channels in use (the Hardware Reference Manual's chart, 2 to 4) or 4 a
dot for a line, 2 CPU cycles each. Until then `DMACONR` has `BBUSY`; at the
end the `BLIT` interrupt comes (level 3), which also wakes a `STOP`. A
program waiting by reading `DMACONR` makes time go on (half of what is left
each read, as its waiting loop would): no register access is needed for
every cycle. The CPU does not slow down while the blitter works (`BLTPRI`,
"blitter nasty"). The blitter uses the clocks the refresh and the bitplanes
leave free, so a blit lasts longer while the picture is shown. The program
finds the data at once, but the beam does not: the words an area blit has
not got to yet are seen as they were (Toki draws the next picture in the one
still on the screen).

**Paula.** The four audio channels by DMA: from `AUDxLC`, `AUDxLEN` words,
one byte every `AUDxPER` colour clocks (at least 124), at volume
`AUDxVOL`; location and length taken again at the end of each block, with
the channel's interrupt (level 4) when they are taken, so the program can
already set the next block. When a channel starts (its bit in `DMACON`),
location and length are taken at once, at the write: many games
(Flashback's sound effects) write those of the block to repeat right
after, often a silent word, and the sample must play all the same. With DMA off, words written to `AUDxDAT` play
once each, with the interrupt when Paula wants the next. Channels 0 and 3
left, 1 and 2 right (a quarter of each side goes to the other, for
headphones). Samples are made on the emulated time, at the host's rate, and
an SDL thread plays them; time is kept in step with the host every frame,
so they come at the right speed. `ADKCON` modulation and the low-pass
filter (the LED) came after M8 (§18). `AMI68X_AUDIO=none` plays nothing;
`AMI68X_WHDWAV=file.wav` writes all the sound to a WAV, on the emulated
time (tests). The host's sound card: the driver SDL picks (WASAPI on
Windows), else the others in turn (DirectSound, winmm); with no console,
`whdload.log` says which one plays, or why none does.

**Ports.** Port 0: the host mouse over the window (`JOY0DAT` counts one
lowres pixel or one line at a time; left button on bit 6 of CIA-A port A,
right and middle on `POTGOR`). Port 1: the host's first gamepad or joystick
(stick or d-pad, A fire, B second button, Start), and with the `JoyKeys`
option the cursor keys, Ctrl as fire and right Alt as the second button
(those keys then do not reach the keyboard). The game moves its pointer by the mouse's counts, as fast and as far as
it likes, and the host's pointer cannot stay over it: a click in the
window takes the mouse, as emulators do (the host pointer disappears and
only the game's is left; that click does not reach the game) and `F11`
frees it or takes it again; the window's title says so. The keyboard's Menu key (between Alt Gr and the right Ctrl), held down, is the right mouse button held down: with a laptop's touchpad one can so hold the right button and click the left one (in The Settlers the right one on a flag, then the left one, for the geologists). On Windows the
keyboard is a joystick even without the option; for games that want the cursor keys,
Ctrl or Alt as keys there is `NoJoyKeys` (also as a tool type of the icon); `JOY1DAT` encoded as the
hardware does, fire on bit 7 of CIA-A port A, the second button on
`POTGOR`. `resload_ReadJoyPort` reads the same, with the mouse counters for
`RJPF_WANTMOUSE`, and `resload_Delay` also ends on a button press. For
tests `AMI68X_WHDJOY="frame:bits,..."` and
`AMI68X_WHDMOUSE="frame:dx/dy/buttons,..."`.

Tests:

- the QA suite: 257 passed, 0 failed, 67 deferred, as before;
- `tests/whd/blitpaula.s`, our own Slave: `BBUSY` right after `BLTSIZE`,
  the wait ending after a few reads, `BLIT` in `INTREQR`, a clear and a
  shifted copy, the `BLIT` interrupt waking `STOP`; channel 0 with a square
  wave, ten `AUD0` interrupts with `STOP` at the right distance (63 lines);
  the joystick (`JOY1DAT`, fire on CIA-A, `ReadJoyPort`) and the mouse
  (`JOY0DAT`, its button, `ReadJoyPort` with `RJPF_WANTMOUSE`). The WAV
  produced is measured (`tests/wavsquare.py`): 2216.8 Hz, with the expected
  amplitudes on both sides;
- `tests/whd/blitbeam.s`: a blit over the bitplane being shown, from the top
  and from the bottom; where the beam gets first, what was there is seen.

As a check on the tests, two deliberate mutations (a blit over at once, an
audio interrupt that does not come) make `blitpaula.s` fail.

## 16. M8: real demos, the 68000's cycles, the icons

Code: `src/cputime.c` (the cycles), `info_tooltypes` and `whd_run` in
`src/whd_resload.c` (the icons), the `WHDLoad` command at the end of
`src/os_dos.c`, `host_spawn_self` in `src/util.c` and `src/win32.c`.

**The cycles.** With a fixed number of cycles per instruction the CPU was
too fast in tight loops: in TEK's "Electrons at Work" the `BLIT` interrupt
came while the player (P61) was setting up, with A6 not yet `$DFF000`, and
the demo stayed on its loading screen. Now every instruction, when it is
decoded, gets its cycles from the 68000 manual's tables (addressing mode,
size, register or memory); for those that depend on the data a typical
value is taken (`Bcc` taken 10, a shift by 4, `MULU` 70, `DIVU` 140). The
interpreted block adds the cycles up and the chips' clock uses them (only
in WHDLoad mode, which does not use the JIT). `tests/whd/blitpaula.s`
measures a `NOP`/`DBF` loop of 8000 turns (112000 cycles, 246.7 lines of
454 cycles) with the beam: a CPU 12% slower or faster fails the test.

**The stack.** WHDLoad keeps 64 bytes below the active stack (and the
return address) and 64 below the other one for itself: a file area that
meets them is an error. Only, though, for the functions given a length;
`LoadFile`, `LoadFileDecrunch` and `Decrunch` have none and WHDLoad does
not check them (Sanity's "Elysium" Slave loads the decrunched file into
memory that reaches the stack). ami68x now does the same.

**The icons.** An installed game is a drawer with the Slave, the data and a
project icon whose program (Default Tool) is `WHDLoad`; the tool types are
the options (`Slave=`, `Data=`, `PreLoad`, `Custom1=`...). ami68x does not
run WHDLoad: whoever loads a program named `WHDLoad` (the Workbench with
`LoadSeg`, the Shell, `ami68x -w WHDLoad`) gets a small program of
ami68x's own that starts another ami68x on the host, with `--whdload` on
the icon (from the Workbench) or on the arguments (from the Shell, where
Amiga names with a device become host paths). That ami68x has a machine of
its own, as WHDLoad takes the Amiga; the Workbench stays open. On
Windows `ami68x.exe` has no console of its own, and the second one opens
no console window: with no console it started from, its messages go into
`%USERPROFILE%\.ami68x\whdload.log` and, when the game stops with an
error, a window shows the last lines. Before, an empty
console opened behind the game, and closing it closed the game. After an
error of the program (Access Fault, exception, STOP with no interrupt),
below the registers the log also has the lines `  # ` (which the window
leaves out): the Slave and where BaseMem and ExpMem are, the Kickstart file
used, the last 64 blocks run, the code around the instruction and the top
of the stack: what is needed to see, from a player's log, where the program
went wrong.
`ami68x --whdload Game.info` does the same from the host: the current
directory becomes the icon's, the tool types come before the options given
by hand, those in parentheses ("`(PreLoad)`") are off. Like WHDLoad, ami68x reads its own tool types only: the others (the
images of NewIcons, `IM1=` and `IM2=`) are not options and are not
reported. The Slave's name holds in any capitals, as in AmigaDOS:
`Slave=North&South.slave` finds `North&South.Slave` even on a host disk
that tells them apart (Linux). For now the game
must be in a folder of the computer (Work:, say): from a disk image ami68x
says to copy it.

Along the way: booting the HDF with Workbench 3.1, the disk's Workbench
wrote past IntuitionBase's 80 public bytes and, since the ABasiC commit,
landed on a stub of ami68x (Guru "unknown line-A opcode"): IntuitionBase
now has 1024 bytes.

**Compatibility matrix.** Tried with the installs from whdload.de and the
data from Aminet (neither is in this repository):

| Program | Result |
|---|---|
| Lemon, "Announce" | runs: pictures, text, credits, 3D part, music; a mouse click moves it on |
| TEK, "Electrons at Work" | runs: face, logo, music (after the real cycles) |
| Rebels, "Coma" | runs: vectors, 3D figure |
| Sanity, "Elysium" | runs: the first time it decrunches and saves the file, then zooming pictures and music |
| TSL, "Announcetro" | no: `TDREASON_WRONGVER`, Aminet's file is not the version of the install |
| TBL, "Captured Dreams" | no: it needs AGA (`TDREASON_REQAGA`); runs after §19 |
| Ocean, "The Addams Family" (Slave 1.3, disk image) | runs: titles, Ocean logo, menu, the scrolling game, the music |
| Flair, "Oscar" AGA (Slave 1.8) | runs after §19: logo, controls, loading, the scrolling game, the music; AGA from the Slave's name |
| Infogrames, "North & South" (Slave 1.5, Kickstart 1.3) | runs: logo, credits with the music, the language chosen with the mouse, the title and the menu |
| Delphine, "Another World" Italian (Slave 2.4, Kickstart 1.3) | runs up to the code wheel (the Slave removes it only from the French and English versions); it used to stop with `TDREASON_DOSREAD` 103, because `resload_Examine` wrote the FIB's 32 reserved bytes over `kickfs.s`'s lock |
| Sensible, "Cannon Fodder" CD32 (Slave 1.2, for WHDLoad 13) | works: intro, mission 1 and the game; it used to stop with `TDREASON_PATCHALIGN` (a `PL_L` at an odd address: WHDLoad checks the alignment only for Slaves made for 17 or later) and then with an illegal instruction (a 2-byte `PL_S`: WHDLoad writes a `NOP` there, not a `BRA.W`) |
| MicroProse, "Civilization" AGA (Slave 1.1 of 2009, Kickstart 3.1) | works: choice of the controls, titles, intro and a match (a city founded, turns played), with `Turbo=8` by itself (§26); it used to stop with `TDREASON_MUSTREG` (`WHDLTAG_Private3` at 0, that is WHDLoad not registered: registration ended with 18.2, and ami68x now answers 1) |

Tests:

- the QA suite: 257 passed, 0 failed, 67 put off;
- `blitpaula.s` with the cycle measurement;
- an icon made by `tests/whdicon.py` (an image, the Default Tool, the tool
  types `Slave=display.slave`, `(Custom1=3)`, `Custom1=2`, `PreLoad`)
  started with `ami68x --whdload Game.info`, with `ami68x -w WHDLoad Game`
  (the Workbench's WBStartup message) and from the Shell with
  `tests/whd/shellcmd.s` (`SystemTagList("WHDLoad Slave=... Custom1=2")`):
  each time frame 50 of `display.s` in EHB, checked pixel by pixel.

As a check on the tests: a 68000 12% slower fails `blitpaula.s`, a
`WHDLoad` not recognised fails the Workbench and Shell tests. Locally, a
double click on the icon in a HDF's real Workbench 3.1 started the game
with its tool types.

## 17. After M8: archives as data, games on disk images

Code: `src/whd_vfs.c` (the archives), the `WHDLoad` command at the end of
`src/os_dos.c` (the disk images), `host_spawn_self_h`, `host_spawn_ended`
and `host_rm_tree` in `src/util.c` and `src/win32.c`.

**`Data=` as an archive.** As with WHDLoad's VFS, `Data=game.lha` or
`Data=game.zip` (also the Slave's `CurrentDir`) is an archive instead of a
directory. ami68x unpacks it once, at the start, into a temp directory of
the host, which becomes the data directory and is removed at the end; all
the resload functions stay as they were. The data is read-only: without
`SavePath` a write or a delete fails with `ERROR_DISK_WRITE_PROTECTED`
(214), as in WHDLoad. LhA archives go through `src/lha.c` (`-lh0-`,
`-lh5-`, `-lh6-`, `-lh7-`); Zip members may be stored or deflated, decoded
by a decoder written here after RFC 1951, with each file's CRC-32 checked.
Absolute names or names with `..` are not written.

**Games on disk images.** A game installed in an HDF or an ADF cannot be
reached by the other ami68x, and two programs writing to one image would
break it. So ami68x's `WHDLoad` command copies the game's drawer (the
icon's, or the current directory in the Shell) into a host temp directory
(512 MB at most), starts the other ami68x there and waits for it to end
with `Delay()` of half a second, so the Workbench goes on; then it puts the
new or changed files (saves, high scores) back on the image and deletes
those the game deleted. Untouched files are not written again.

Tests:

- the QA suite: 307 passed, 0 failed, 17 put off (shadow memory and the
  `d` bit, which have no meaning on the host); the 50 new ones are those
  with `Data=data.lha` and `Data=data.zip` of the DEV package, including
  the two writes that must fail with 214;
- the deflate decoder on archives made by Python at levels 0-9 (empty,
  random and repetitive files, subdirectories) and on a damaged one;
- an HDF made by `tools/mkadf.py` with the game's drawer: started with
  `ami68x -w WHDLoad DH0:Gioco/Game` (the Workbench's message) and from the
  Shell (`CD DH0:Gioco` + `WHDLoad Slave=...`); the frame saved by the game
  comes back on the HDF, read with `xdftool`, and the file system stays
  clean.

## 18. After M8: `resload_Protect*` and `ADKCON`

Code: `src/whd_cpu.c` (the protected areas), `x86_emul_access` in
`src/chip_custom.c`, `g_page_hook` in `src/main.c`, `host_mem_protect` in
`src/util.c` and `src/win32.c`; `src/whd_paula.c` (modulation and filter).

**Protected areas.** WHDLoad uses the 68030-68060's MMU; ami68x uses the
host's. `resload_ProtectRead`, `ProtectWrite` and `ProtectReadWrite` take
the host access away from the 4 KB pages the area touches (none for
reading, read only for writing). An access to one of those pages faults
into the handler: the x86 instruction (an interpreter `mov`, `movzx` or
`movsx`) is decoded; if the 68000 is running an instruction and its bytes
meet an area that forbids it, that is WHDLoad's "Access Fault" exception
(`TDREASON_EXCEPTION`, with the area, the address and the instruction);
otherwise the access is done on the page, unprotected for that moment, and
the program goes on. So accesses next to the area (in the same page but
outside it) work, as with the MMU. Accesses that are not the 68000's (the
blitter, the display, audio DMA, the resload functions) are not checked:
the protection is off until the next block. At most 16 areas, inside
BaseMem or ExpMem and not on the SSP's page; `ProtectRemove` wants exactly
an area protected before; otherwise `TDREASON_ILLEGALARGS`, as in WHDLoad.

`resload_ProtectSMC` write-protects the area and notes who changes each
byte (the write goes on); an instruction translated from changed bytes is
self-modifying code: `TDREASON_SMC`, with the instruction and the one that
changed it. It does not go with other protections, as in WHDLoad. As on
the 68040 and 68060, instruction fetches are not checked.

**`ADKCON`.** A channel that modulates another (`USExVy`, `USExPy`) is not
heard; each of its words lasts one period and goes to the next channel's
volume (bits 6-0) or period, by turns when both are on (volume first).
**The filter.** With the LED on (CIA-A PA1 low) the sound goes through a
2-pole Butterworth low-pass at 3275 Hz, as on the A500 and A1200.

Tests:

- `tests/whd/protect.s`: accesses next to the areas that go on, the blitter
  writing in a protected area, `ProtectRemove`, code copied before
  `ProtectSMC` that runs; and the cases that must stop it: a write, a read
  and a byte inside the areas (`Access Fault`), the area on the stack's
  page and a wrong `ProtectRemove` (`ILLEGALARGS`), changed code run
  (`SMC`); under Windows too (wine);
- `tests/whd/audio.s` with `tests/wavmod.py`: the periods and volumes by
  turns measured in the WAV, the modulating channel silent, the filter
  rounding the square wave without changing its frequency.

## 19. After M8: the AGA chips

Code: `src/whd_display.c` (Lisa), `src/chip_custom.c` (Alice),
`src/whd_resload.c`; `src/whd_patch.c` (`resload_Relocate`).

**When.** A Slave with `WHDLF_ReqAGA`, or the `AGA` option on the command
line or in the tool types, finds an A1200: Alice in `VPOSR` ($23), Lisa in
`DENISEID` ($F8), `WHDLTAG_CHIPREVBITS_GET` = $0F, and the two new
registers as after reset (`BPLCON3` = $0C00, `BPLCON4` = $0011). Without
it the machine stays ECS and OCS/ECS pictures don't change (`display.s`
gives the same pixels on both chip sets, except half-brite: on AGA it is
exactly half of the 24-bit colour). Slaves older than `WHDLF_ReqAGA`
(before version 13) only say it in their name: for them an "AGA" in
capitals in the Slave's file name or in `ws_Name` counts too
(`OscarAGA.Slave`), since WHDLoad runs them on an A1200. The `ECS` option
takes AGA away from these too, `AGA` gives it to all.

**The bitplanes.** Up to 8 planes (`BPU3`), lores, hires and super hires
(`SHRES`); `FMODE` fetches 1, 2 or 4 words a plane. The fetch goes in
blocks: with `FMODE` = 3 in lores a block is 64 pixels and the DMA ends
the block after the one `DDFSTOP` falls in, so $38-$D0 takes 384 pixels
and programs use a modulo of −8 to get 320 (as on the chip). `BPLCON1`'s
scroll reaches 64 pixels with the high bits, but no further than a fetch
block: with `FMODE` = 1 in lores (32 pixels) the value 47 is 15, as on the
chip. Oscar writes just 47 in every other frame; before, a 31-pixel strip
on the left showed the background instead of the level.
With a wide fetch the data come out only at every whole block, counted from
the place of `DDFSTRT` = $38: Oscar's panel (`FMODE` = 1, from $30) thus shows
16 pixels further right than its fetch would allow.

**The colours.** 256 24-bit registers: `BPLCON3` picks the bank of 32
(`BANK`) and the low half of the 4 bits (`LOCT`); a write without `LOCT`
sets the high 4 bits and copies them into the low ones, as Lisa does. The
copper also queues the `BPLCON3` writes, so the order between bank and
colours stays the list's. HAM8 (2 control planes, 6 data planes), HAM6 and
half-brite also with 8 planes, `KILLEHB`, `BPLAM` (the XOR on the colour
number), the 4+4-plane dual playfield with `PF2OF` (playfield 2's colour
offset), the black border with `BRDRBLNK`, `DIWHIGH`.

**The sprites.** `FMODE` makes them 16, 32 or 64 pixels wide (control and
data words fetched 2 or 4 words at a time), `ESPRM` and `OSPRM` pick the
colour bank of the even and odd sprites, `SPRES` the resolution, plus the
fine position bit in the control word.

**`resload_Relocate`.** Captured Dreams has an executable without
`HUNK_END` between one hunk and the next; now, like `LoadSeg`, each
`CODE`/`DATA`/`BSS` block starts a new hunk.

The 31 kHz modes, scan doubling and the sprites in the border came later:
§21.

Tests:

- `tests/whd/aga.s`: 8 planes fetched 64 bits at a time, the palette
  written by banks with `LOCT`, the copper switching to HAM8, to `BPLAM`,
  to dual playfield with `PF2OF` and to sprite bank 3, a 32-pixel-wide
  sprite, `DENISEID` checked; frame 50 checked pixel by pixel;
- `tests/whd/display.s` with the `AGA` option: the same picture;
- `aga.s` without `WHDLF_ReqAGA` (`-DNOREQ=1`): AGA from the Slave's name;
  with `ECS` the Slave finds an ECS Denise and stops;
- by hand (Aminet, not in this repository): TBL, "Captured Dreams" (A1200,
  1997): the HAM8 and 256-colour pictures, the titles, the music.

## 20. After M8: kickemu, the user's Kickstart

Code: `src/whd_kick.c`; the memory layout in `src/whd_resload.c`; the
Workbench's launcher in `src/os_dos.c`.

**What the Slave asks for.** Slaves built on `kick13.s`, `kick31.s` and
the like (games and programs that want the operating system) name a
Kickstart image: `ws_kickname`, `ws_kicksize`, `ws_kickcrc`, or with
`ws_kickcrc` = −1 a table of CRC16s and names. WHDLoad loads it from
`DEVS:Kickstarts` at the start of ExpMem and relocates it there with the
`.RTB` file; the Slave patches it (`resload_Patch` at offsets from its
start) and jumps to its entry (`jmp (2,a0)`).

**What ami68x does.** The address space is all its own: it puts ExpMem
at $200000, below 16 MB like an A500's Zorro II fast RAM (the Slave's fast
memory follows the image), and keeps a second copy of the image where the
ROM is on the Amiga ($FC0000 for 256 KB, $F80000 for 512 KB). The two
copies are one: what is written to either (the Slave's patches,
`resload_Patch`, the game) shows at once in the other. The image runs as
it is, without relocation and without `.RTB` files: its absolute jumps go
to the copy at the ROM's address, and the Slave's patches by offset from
ExpMem land on the same bytes. ExpMem below 16 MB is for Slaves that look
at the top byte of an address: The Secret of Monkey Island's (JOTD, v3.5)
reads the room data only from addresses whose top byte is 0 or ExpMem's,
and with ExpMem at $FC0000 (fast memory past $1000000, top byte $01) it
drew no backgrounds. An ExpMem over 8 MB, which does not fit there, goes
back to the ROM's address. After a table, `ws_kickcrc` says which image
was loaded, as in WHDLoad. `resload_LoadKick` (from older Slaves, before
`ws_kickname`) first moves ExpMem to $200000, with its contents.

**Where it looks.** The images are the user's (Amiga Forever, or read from
an Amiga): ami68x contains none and downloads none. The directories of
`AMI68X_KICKSTARTS` (separated by `;`), then `~/.ami68x/Kickstarts`; a game
started from ami68x's Workbench (double click or Shell) also gets its
`DEVS:Kickstarts`, copied to the host if it is on a disk image (and
removed at the end). In each directory first the name (case ignored),
then any file of the right size with the right CRC16: so
`amiga-os-130.rom` serves for `kick34005.A500`. Amiga Forever's encrypted
images (`AMIROMTYPE1` and the data XORed with `rom.key`, in the same
directory) and dumps with each word's bytes swapped are read.
Otherwise `TDREASON_LOADKICKLOAD` (not there, or `rom.key` missing, with
the directories looked in) or `TDREASON_LOADKICKCRC` (a file with that name
but another CRC16).

Larger than 512 KB, no: WHDLoad itself only uses the 1.2, 1.3 and 3.1
images (its requirements page), and the Slaves of CD32 games
(`kickcd32.s` in the DEV package) use the A1200's 3.1 with lowlevel,
nonvolatile and freeanim inside the Slave. From the machine they want the
CD32 pad: §21. A Slave that asks for a larger image stops and says so.

Tests:

- `tests/whd/kick.s` on images from `tests/whdkick.py`: 256 KB that are not
  a Kickstart, with a CRC16 of $C0DE; the Slave asks for a table (the first
  name is missing), checks `ws_kickcrc`, ExpMem at $200000, the fast memory
  after it, that a write to ExpMem reads back at $FC0020 and one to $FC0024
  in ExpMem, then patches the image and jumps into it; the image's code
  takes its own address with `lea (pc)` (it must be $FC0000), reads a long
  at $FC0010 and jumps to $FC0200, where the patch brings it back to the
  Slave. By name, by CRC16, word-swapped, encrypted with `rom.key`, and
  with `-DOLD=1` an older Slave that calls `resload_LoadKick`; then the
  cases that must stop it (`rom.key` missing, another CRC16, no image);
  last from ami68x's Shell with `DEVS:` on the host and on an HDF;
- with a real Kickstart it is not tested here: no ROM in the repository
  nor on the test machine. By hand, with the user's ROM: North & South,
  Another World, The Secret of Monkey Island.

## 21. After M8: `resload_Delta`, PAL and NTSC, the 31 kHz modes, scan doubling, sprites in the border, the CD32 pad

Code: `src/whd_resload.c` (`resload_Delta`, the options), `src/whd_chips.c`
(the beam and the clock), `src/whd_display.c`, `src/chip_custom.c`,
`src/whd_input.c` (the pad).

**`resload_Delta`.** Applies a WDelta file (the format of Bert Jahn's
WDelta/WPatch, Aminet `util/cli/WDelta.lha`) to a file of the game: Slaves
use it to turn a version of the game into the one they know. The `WDLT`
header gives the lengths of the source file, of the result and of the
data, the three CRC16s and the header's own; then the commands, one byte
each: copy from the source, replace (skip in the source and copy from the
delta), insert from the delta, skip, for 1-32 bytes or, with bit 7, up to
8223. The errors as in WHDLoad: `TDREASON_WDLTWD` (not a WDelta, or a
damaged one), `TDREASON_WDLTIN` (the source is not the file the delta was
made for, with both CRC16s), `TDREASON_WDLTAPPLY` (the commands do not reach
the right end), `TDREASON_WDLTOUT` (the result does not have the expected
CRC16). The code is written from scratch on the format: nothing of WDelta
is in the repository.

**PAL and NTSC.** The machine is PAL. With the `NTSC` option (on the
command line or in the tool types) it is NTSC: an NTSC Agnus in `VPOSR`
(bit 12), the 68000 at 7.16 MHz instead of 7.09, the E clock at 715909 Hz
(the CIAs, `Delay`, `WHDLTAG_ECLOCKFREQ_GET`), Paula on the NTSC colour
clock, `WHDLTAG_MONITOR_GET` = `NTSC_MONITOR_ID`, `BEAMCON0` without the
`PAL` bit, 263 lines (262 in the short frames of interlace) at 60 Hz and a
704 x 470 picture. The `PAL` option makes it PAL again. On both, as on the
ECS and AGA chips, the `PAL` bit of `BEAMCON0` written by the program
changes the lines of a frame from the next frame (an NTSC game that writes
0 on a PAL machine runs at 60 Hz); the clock stays the machine's. The real
time of a frame follows: the frame's cycles divided by the clock.

**The 31 kHz modes.** With `VARBEAMEN` in `BEAMCON0`, `HTOTAL` and `VTOTAL`
make the line and the frame: productivity (`BEAMCON0` $1B88) has 114 colour
clocks a line and 525 lines, 31 kHz and about 59 Hz. With fewer than 150
colour clocks a line the picture turns to super hires, one row on the
screen for each line of the beam, and shows the line between the
horizontal blanking (`HBSTOP`-`HBSTRT`) and the lines between the vertical
one (`VBSTOP`-`VBSTRT`, with `VARVBEN`): productivity gives 672 x 497. The
window changes size with the mode. `VPOSR` gives V9 and V10 too; super
hires (`SHRES`) is there on ECS as well, as on the ECS Denise.

**Scan doubling (AGA).** `FMODE` `BSCAN2`: all planes take `BPL1MOD` on the
lines with the parity of the window's first line and `BPL2MOD` on the
others, so each line of data is shown twice; `SSCAN2`: each line of a
sprite's data lasts two lines.

**Sprites in the border.** `BRDSPRT` in `BPLCON3` (with `ECSENA` in
`BPLCON0`) shows the sprites outside the window too; it is decided pixel by
pixel, as the copper leaves it. `BRDRBLNK` (the black border) now works on
ECS too, also with `ECSENA`.

**The CD32 pad.** A game controller on the host (or a joystick with 4
buttons or more) is a CD32 pad on port 1: A red, B blue, X yellow, Y
green, the shoulders reverse and forward, Start play. The seven buttons
come out the way the pad sends them: with `POTGO` driving pin 5 low
(`OUTRX` set, `DATRX` clear) the pad latches them, and each rising edge of
the fire line, driven by CIA-A (`DDRA` and `PRA` bit 7), shifts out the
next one on pin 9 (`DATRY` in `POTGOR`, low: pressed): blue, red, yellow,
green, forward, reverse, play, then a high bit and low ones, which is how
programs (lowlevel.library, the CD32 Slaves' `ReadJoypad.s`) tell a pad
from a joystick. `resload_ReadJoyPort` gives `RJP_TYPE_GAMECTRL` with all
seven buttons; without a pad, `RJP_TYPE_JOYSTK` as before.

A plain joystick (or the JoyKeys keys) answers as a pad too when the
program reads its buttons that way: fire is red, the second button blue.
A real pad, until it is read that way, is a two-button joystick, so
joystick games see no difference; some games, like Super Street Fighter II
Turbo at the character choice, read only the pad, and before fire did not
confirm. The CIA reads the pin's level: a pressed button pulls its line to
zero even while the CIA drives it high. `resload_ReadJoyPort` stays
`RJP_TYPE_JOYSTK` for the joystick.

Not done: the sync signals (`HSSTRT`, `VSSTRT` and the others) have no
effect, there is no monitor; NTSC lines are all 227 colour clocks long (on
the chip 227 and 228 alternate).

Tests:

- `tests/whd/delta.s` on files written by `tests/whddelta.py`: a delta with
  all the commands, long and short lengths, compared with the expected
  result; then a damaged header, a wrong source, a truncated delta and a
  wrong CRC16 of the result, each with its exit reason and its message;
- `tests/whd/scan.s` (AGA): a plane with `BSCAN2` and the modulos −40 and
  0, a sprite with `SSCAN2`, the copper turning `BRDSPRT` on halfway down
  the screen; pixels checked;
- `tests/whd/ntsc.s`: `VPOSR`, the E clock and the monitor, the lines of a
  frame read from the beam, then `BEAMCON0` with the other `PAL` bit;
  without options, with `NTSC`, with `NTSC PAL`, and one that expects PAL
  on an NTSC machine (it must stop); the size of the picture;
- `tests/whd/vga.s`: the ECS productivity screen, 525 lines read from the
  beam, a super hires plane with alternate lines; the 672 x 497 picture
  checked pixel by pixel;
- `tests/whd/cd32pad.s`: port 1 read the way the CD32 Slaves do (10 bits
  to recognise the pad, then the 7 buttons) and with `resload_ReadJoyPort`,
  with a pad holding blue, yellow, forward and play, and with a joystick.

## 22. After M8: the `d` bit, the write cache, the shadow memory

Code: `src/util.c` (`host_prot_get`/`host_prot_set`), `src/os_dos.c`,
`src/whd_files.c`, `src/whd_resload.c` (`resload_Control`).

**The `d` bit.** The AmigaDOS protection bits the host does not have (first
of all `d`, "not deletable") are kept beside the file: in the extended
attribute `user.amiga.protection` on Linux and macOS, in the NTFS stream
`file:user.amiga.protection` on Windows, as `fib_Protection` in eight hex
digits (bit 0 set: not deletable). `R` and `W` always come from the host's
permissions. `SetProtection` writes it (0 removes it), `Examine`, `ExNext`,
`ExAll` and `resload_Examine` show it, `DeleteFile` and
`resload_DeleteFile` refuse with `ERROR_DELETE_PROTECTED` (222), and so does
`resload_SaveFile` on a protected file. On a filesystem without extended
attributes the bit is not kept and `SetProtection` says so.

**The write cache.** With `PreLoad` (and without `NoWriteCache`) WHDLoad
keeps writes in memory and puts them on disk when the game quits: an error
only shows there. ami68x always writes at once; a write or a delete the host
refuses, with the cache on, does not stop the game: the data goes to a copy
in the host's temporary directory (which later reads find in place of the
file, or the file is missing if it was a delete), and on quitting ami68x
reports it as WHDLoad does, `TDREASON_FCFLUSH` with the DOS error number,
exit code 167. Without the cache the error goes back to the game at once,
as before.

**The shadow memory.** WHDLoad keeps a copy of the low and the high part of
BaseMem, swapped with the operating system's, and with `WHDLTAG_Private8`
and `Private9` it says where they end; its QA suite saves files across those
borders. Here BaseMem is one block of host memory and nothing changes at the
borders: `Private8` and `Private9` give a quarter and three quarters of
BaseMem (aligned to 4 KB), `Private6` and `Private7` 0, and writes across
them work like the others.

Tests:

- the QA suite: 324 passed, 0 failed, none put off; the 17 new ones are
  tests 5611-5634 (saves across the shadow memory's borders) and 5710-5726
  (`data/protected_delete` with the `d` bit cleared, which `qa.pl`
  protects: deletes refused at once or, with `PreLoad`, at the end with
  `FCFLUSH`). On a filesystem without extended attributes the 9 `d` bit
  tests are skipped, with the reason;
- `tests/vbcc/protezione.c` (in `tests/run_gui.sh`): `SetProtection` with
  `FIBF_DELETE` on a host file, `Examine` showing it, `DeleteFile` failing
  with 222, then the bit cleared and the file deleted.

## 23. Measurements: speed, audio, `AMI68X_WHDSTATS`

Code: `src/whd_chips.c` (`host_sync`, `whd_stats_print`),
`src/whd_paula.c` (the audio ring).

**`AMI68X_WHDSTATS=1`.** On quitting ami68x prints on stderr: the frames,
Amiga time against real time, the host's work per frame (average and
maximum, against the 20 ms of a PAL frame), how many times faster than real
time it could go, the late frames, the CPU time, and for the audio the
latency (samples waiting), the underruns and the samples dropped. The
figures start with the first frame, without the starting up.

**The audio.** The emulation makes a frame of samples at a time (20 ms),
the sound card asks for them in buffers (1024 samples, 23 ms): with the
ring almost empty the two rhythms met and gaps came out, about three a
second (85 in 30 s on Oscar). Now the sound starts, and starts again after
a gap, only with three buffers waiting, and the rate the ring is filled at
follows how full it is, up to 1% either way: the sound card's clock and
the one the emulation keeps time with never go exactly together (SDL's
dummy driver runs 0.5% fast). Too far ahead, the excess is dropped. The WAV
of `AMI68X_WHDWAV` stays at the exact rate. Audio latency: 40-50 ms on
average, 90 ms at most.

**Results.** A virtual 2.3 GHz Xeon on Linux (a cloud machine, slower than
a gaming PC), the interpreter (WHDLoad mode does not use the JIT), 60 s of
each program in real time with SDL's dummy video and audio
(`SDL_VIDEODRIVER=dummy`, `SDL_AUDIODRIVER=dummy`, which consumes the
samples at the real pace), with scripted input reaching the game:

| Program | Work per frame (average / maximum) | Headroom | CPU | Late | Audio gaps |
|---|---|---|---|---|---|
| The Addams Family | 2.5 / 12.9 ms | 7.9× | 12% | 0 | 1 (under 1 ms) |
| Oscar AGA | 2.6 / 8.9 ms | 7.8× | 12% | 0 | 1 (under 1 ms) |
| North & South (Kickstart 1.3) | 2.0 / 8.9 ms | 10× | 10% | 0 | 2 (1 ms) |
| Another World (Kickstart 1.3) | 3.7 / 16.2 ms | 5.4× | 17% | 0 | 0 |
| Rebels, "Coma" (3D demo) | 5.1 / 22.0 ms | 3.9× (4.4× measured with `AMI68X_WHDFAST`) | 24% | 1 (2 ms) | 0 |
| TBL, "Captured Dreams" (AGA demo) | 1.6 / 14.4 ms | 12.5× | 8% | 0 | 1 (1 ms) |

Headroom is how many times faster than real time the host could go (20 ms
divided by the average work). Under Wine, with the Windows build, Oscar
gives the same figures (2.1 ms a frame, 11% CPU, no gaps).

Test: `tests/run_whd.sh` runs `display.s` for 50 frames with
`AMI68X_WHDSTATS=1` and checks the lines printed and that Amiga time is
between 90% and 110% of real time.

## 24. Smooth scrolling: vsync, locking to the display, 50 Hz full screen

Code: `src/whd_display.c` (`measure`, `plan`, `present`,
`whd_display_wait`), `src/display_sdl.c` (`disp_vsync`, `disp_fullscreen`),
`src/whd_chips.c` (`host_sync`, `whd_sleep_until`).

**The problem.** A PAL game makes 50 frames a second (49.92 Hz), and almost
every display shows 60. Before, ami68x copied the frame to the window as
soon as it was ready, at the pace of its clock, without waiting for the
display: each frame stayed on screen for one or two refreshes (16.7 or
33.3 ms) in a changing order, and a scroll at a constant speed moved in
jerks, with tearing halfway down the picture as well.

**Now.** The window uses an SDL renderer with vertical sync
(`SDL_RENDERER_PRESENTVSYNC`) and a texture, scaled keeping the aspect
ratio (black bars at the sides). At the start ami68x measures the
display's real refresh (24 presents, the first 8 left out, the mean of the
intervals near the median) and picks one of two modes:

- **The display keeps time.** If the refresh is a multiple of the game's
  rate (50, 100, 150, 200 Hz for PAL, 60 or 120 Hz for NTSC, within 0.8%),
  each frame is shown 1, 2, 3 or 4 times and the emulation follows the
  vertical sync instead of the clock. Every frame stays on screen exactly
  as long: scrolling is as smooth as on the Amiga. The game runs 0.2% fast
  or slow (50 Hz against 49.92), as WHDLoad does on a 50 Hz display, and
  the audio follows (§23).
- **The clock keeps time.** Otherwise (60 Hz with a PAL game, 75 Hz,
  144 Hz...) the emulation runs to its clock and the frame is presented
  with vertical sync: no tearing, but 50 frames over 60 refreshes cannot
  help being a little uneven.

**On a 60 Hz display** there are three ways:

1. **50 Hz full screen.** `F12` or `Alt+Return` (or the `FullScreen`
   option) go full screen and, if the display has a 50 Hz mode (almost
   every HDMI monitor and TV has one, at the desktop's resolution), use it:
   back to the first case, smooth. Without a 50 Hz mode the full screen is
   the desktop's. The refresh is measured again at each change.
2. **`Blend`.** With the `Blend` option ami68x presents at every refresh
   the picture between the last two frames, mixed by where the refresh
   falls in the frame's time: at every refresh the picture moves 5/6 of a
   frame, always the same, instead of 1, 0, 1, 1, 1, 1... Motion is even,
   but moving objects leave a slight trail (two pictures on top of each
   other). It mixes forwards, so it adds no delay. The next frame is
   started just after the last refresh before its time.
3. **A variable refresh display** (G-Sync, FreeSync, VRR) shows each frame
   when it comes: even with no options the frames stay on screen 20 ms
   each.

If the presents stop waiting (the window minimised, covered, a driver
without sync) ami68x notices after 10 frames and goes back to the clock;
it measures again when the window is visible again. `AMI68X_WHDVSYNC=0`
turns the lock off (the clock stays).

**The waits.** On Windows `Sleep` (and mingw's `nanosleep`, which goes
through it) counts whole milliseconds rounded down: each wait of the pace
ended up to 1 ms early. `whd_sleep_until` waits until an instant of the
host's clock with a high resolution timer (Windows 10 1803 and later), and
else with `Sleep` until 2 ms before, then giving the CPU away.

**Measurements** with a simulated display (`AMI68X_WHDFAKEVSYNC`, below),
Oscar for 2500 frames: at 50 Hz the game locks, 0 refreshes missed, every
frame 20.00 ms on screen (standard deviation 0.09 ms), audio without
gaps; at 100 Hz every frame 2 refreshes; at 60 Hz without `Blend` the
frames stay 16.7 or 33.3 ms (deviation 6.7 ms), with `Blend` the picture
moves 0.832 frames at every refresh (deviation 0.008).

**For tests** (not needed to play):
`AMI68X_WHDFAKEVSYNC=hz` simulates a display at that refresh (even with no
window), `AMI68X_WHDPRESLOG=file` writes a line a present (milliseconds,
frame, weight of the mix out of 256). With `AMI68X_WHDSTATS=1` (§23) the
`display:` lines give the refresh measured, the mode, how many times each
frame is shown and the refreshes missed.

Test: `tests/run_whd.sh` runs `display.s` for 150 frames on a simulated
display at 50 Hz (it locks, a new frame every 20 ms, one a refresh), at
100 Hz (each frame 2 times), at 60 Hz (the clock) and at 60 Hz with
`Blend` (0.832 frames a refresh, steady); `tests/whdpres.py` checks the
log of the presents.

## 25. The window's toolbar and saved states

At the top of the game's window there is a bar with six buttons:
**Save state**, **Load state**, **Full screen (F12)**, the picture's
filter and fit, **Filter: HD** and **Fit: stretch** (§28), and the
CPU's speed, **CPU: A500**, **CPU: Auto** or **CPU: x4 (Turbo)** (§26); a
seventh, **Colours: original** / **Colours: steady**, appears for games
that make a sprite colour pulse (§27). In a narrow window the bar goes
on more rows. In full screen
the bar is not there: `F12` (or `Alt+Return`) goes back to the window. A
click on the bar does not go to the game and does not take the mouse; if
the game has the mouse already, `F11` frees it to reach the buttons. At
the bar's right a message says for a few seconds how it went ("State 2
saved", "the state file is damaged"...), or at the bottom of the picture if
there is no room there; the same message goes to stderr.

**The six slots and the panel** (`src/whd_panel.c`). "Save state" and "Load
state" open a panel under the button with the six slots: number, picture,
date and time; the empty ones say so, the last one used is marked. Mouse,
arrows and `Enter`, `1`-`6`, `Esc`, or the joypad (cross, red yes, blue no);
a click outside closes it, one on the other button goes to the other panel.
An empty slot is saved to at once; replacing a state and loading one ask
first, in the panel. In a window too small for the pictures the slots become
a list of lines; in a big one the panel grows by a whole number of times. In
full screen, where there is no bar, or with the mouse taken by the game,
`Shift+F12` opens Save and `Shift+F11` Load: `F11` and `F12` are the
window's already and an Amiga does not have them, so no game misses a key.

While the panel is open the game stands still between two frames
(`panel_run` in `whd_display.c`): the emulated time does not go on and the
picture stays, darker, made only once by its filter; the sound goes quiet
because nothing more comes. Keys and clicks are the panel's: the game only
gets the release of what it had seen pressed, and a key pressed in the panel
is not the game's until it goes up. The drawing goes through `disp_ui`
(`display_sdl.c`), over the picture at the end of each present, so it works
with every filter and fit.

**Resuming at the start.** If the game has a state that can be loaded,
ami68x asks "Resume from the last saved state?" before the Slave starts,
with the picture and the date. The box "Always do this, for every game"
writes the answer in `~/.ami68x/whdload.prefs` (`Resume=Yes` or
`Resume=No`); the settings window changes it (ask, resume, from the start),
and the option `Resume=Ask|Yes|No` (tool type or command line) counts over
the file. The last state is the newest of the six by the date written in the
file, checked whole: if it is damaged, the one before it is taken. Without a
window nothing is asked. The state is loaded before the Slave's first
instruction, with the machine set up. What the Slave had done on the host's
side is done again by the loading: after `resload_LoadKick` ExpMem goes to
its place and the Kickstart's image is at the ROM's address again (its size
is in the file; for older states it is read in the image).

**The state** is the machine as it is between two blocks of instructions,
where the 68k's registers are all in `g_cpu` and no resload function is
half done (`src/whd_state.c`): the memory the Slave can reach (BaseMem,
the resload tower and WHDLoad's private data, the Slave, ExpMem, also in
the ROM's place with kickemu), the CPU, and the state of each part of the
machine, which each module gives as a list of fields to `whd_sio`: the
custom chips' registers (`chip_custom.c`), the clock, the beam and the
CIAs (`whd_chips.c`), copper, sprites and palette (`whd_display.c`),
Paula's four channels (`whd_paula.c`), the mouse counters and the CD32
pad (`whd_input.c`). The joystick, the keys and the buttons stay as the
host has them at that moment; keys waiting are dropped, and the frames'
pace starts again from now.

**The file** is next to the Slave, with its name and `.state`
(`OscarAGA.Slave` → `OscarAGA.state`, slot 1; the others
`OscarAGA.2.state` ... `OscarAGA.6.state`): it stays from one game to the
next.
A game started from a disk image runs on a copy (§17), and at the end the
new files go back onto the image, so the state does too. Pages that are
all the same byte are written as that byte: Oscar AGA takes 1.3 MB, North
& South 700 KB. It is written to a temporary file, then renamed, so an
error does not spoil the state before. A state is for this version of
ami68x and this Slave: the header gives the version, the size of the
fields, a hash of the Slave, BaseMem, ExpMem and the machine (AGA, NTSC,
FullChip); a state of another game, of another version or damaged is
refused before anything changes, and the game goes on. A state saved
before `resload_LoadKick` moves ExpMem back where it was. After the state,
at the end, there are the picture (256 x 192 at most, the part of the frame
that shows) and 40 bytes with the date, a checksum and the sizes: the panel
reads only the beginning and the end of the six files. Older states, without
this end, load as always; the panel shows the file's date and "no picture".

Not part of the state: files the game wrote itself (high scores, its own
saves). While the game uses `resload_Protect*` (§18) no state is saved:
the protected areas live in the host's pages.

**For tests**: `AMI68X_WHDSTATE=30:s,200:l` saves at frame 30 and loads at
frame 200 (each once: loading takes the frame count back);
`s2` and `l2` choose the slot. `AMI68X_WHDSTATEFILE=file` uses another file
(for the slots after the first, with the number before the extension).
`AMI68X_WHDUI=[frame:]step,...` tries the panel and the question without a
display too (`SDL_VIDEODRIVER=dummy`): the steps, one after the other, are
simulated events (`tool=0` a click on the bar's first button, `click=x/y`,
`key=Return`, `key=Shift+F12`, `size=300x330`) or `shot=file.bmp`, the window
as it is with the panel over it. A panel that would wait for ever closes as
with `Esc`. `AMI68X_SETTINGSSHOT=file.bmp` saves the settings window and
closes it. For example `AMI68X_WHDUI="200:tool=0,shot=save.bmp,key=2"` saves
in slot 2.

Test: `tests/run_whd.sh` runs `tests/whd/state.s` (the VBL counts frames
in ExpMem and colours the screen from the count, `Custom1` and CIA-A timer
A; the main loop counts in D5 and writes it into a copper list): it saves
at frame 30 with `Custom1=0`, then in another run with `Custom1=1` loads it
at frame 10, and frame 60 is the same as in the first run and not as
without the state. A state missing, truncated, of another version or of
another Slave changes nothing. Then two slots from two different runs, a
state without its end, `Resume=` as an option and in the file, a damaged
state that is not resumed; and the panel with simulated events: an empty
slot, the question accepted and refused, keys that do not reach the game
(after the pause the frames are those of a run without it), the list in a
small window, the question at the start with its three answers.
`tests/whd/statekick.s` resumes a state saved after `resload_LoadKick`. By hand, with real games: a state saved in
one run and loaded in another gives, 150 frames later, a picture identical
byte for byte (Oscar AGA, North & South, The Addams Family).

## 26. `Turbo`: a faster 68000

In the WHDLoad mode the CPU is a 68000 at 7.09 MHz with the manual's
timings (§23, `src/cputime.c`), as on an A500. Some games are jerky on an
A500 because the CPU cannot keep up: The Secret of Monkey Island draws
each picture with the CPU (chunky to planar) and on an A500 makes about 6
a second, while its animation is made for up to about 15. On a faster
Amiga (an A1200, an accelerator board) the same games are smooth.

**The option `Turbo`** (tool type or command line) makes the CPU 4 times
as fast, `Turbo=2` ... `Turbo=8` as many times as wanted; `Turbo=1` is the
A500. The chips keep their time, as with an accelerator board: frames
last 20 ms, the CIA timers, the blitter, the audio and the beam do not
change; the 68000 runs more instructions in that time. In `whd_tick`
(`src/whd_chips.c`) the instructions' cycles are divided by the factor
before they become emulated time (the remainder is kept for the next
block, so nothing is lost).

**Automatic Turbo** (`Turbo=Auto`, or `CPU: Auto` on the bar): the CPU
goes 4 times as fast (or as `Turbo=N` says, if given) only when the game
is late, and goes back to an A500's when the game is calm. At each frame
`turbo_frame` (`src/whd_chips.c`) looks at whether the CPU waited in the
frame before: a `STOP`, `resload_Delay`, or the same block run three
times in a row with the same registers or after reading `DMACONR`,
`VPOSR`, `VHPOSR`, `INTENAR`, `INTREQR` or a CIA (the loop that waits for
the beam or the VBL). A frame without a wait is "late". Faster if in the
last 100 frames the game waited at least once (that is, it has a pace to
keep) and in the last 25 it was late at least once; else A500. So a
loading or a loop that counts without waiting does not turn Turbo on,
and a scene the game makes in time goes back to the A500 at once.

**The button** on the bar (§25) goes round `CPU: A500` →
`CPU: Auto (A500)` / `CPU: Auto (x4)` (in brackets the speed of that
moment) → `CPU: x4 (Turbo)` → `CPU: A500`, while playing, without
starting again. A message on the bar says the choice. **The choice is
remembered for each game**: it goes in the file `<Slave>.ami68x` next to
the Slave (for Monkey Island `SecretOfMonkeyIslandIt.ami68x`, one line
`Turbo=Auto`), which is read at the next start. The options `Turbo`,
`Turbo=N`, `Turbo=Auto` and `NoTurbo` (A500) count more than the file. A
saved state does not hold the choice.

Measures on Monkey Island (different pictures a second, in the same part
of the introduction): A500 5.8; `Turbo=2` 12.3; `Turbo=3` 15.6; `Turbo`
15.3 (the game makes no more). The host's work grows little: from 2.1 to
3 ms a frame on average, of 20.

With `Turbo=Auto`, on the first frames (frames faster than an A500's):
Monkey Island 8570 of 9000, North & South 2700 of 3000, Oscar 1596 of
3000, The Addams Family 571 of 3000.

**Why it is not the default.** Many games make one step for each picture
drawn: if the CPU is faster they draw more pictures and the game runs
faster than on an A500. With `Turbo=Auto` the introductions of North &
South and of Oscar go on faster than on an A500 (at frame 2900 they are
further on), and North & South costs the host from 1.7 to about 9 ms a
frame. The same for a game that counts time with the CPU's cycles (few:
Slaves usually fix that). Monkey Island instead follows the VBL: faster
is only smoother. That is why it starts as an A500 and the choice is made
game by game, once.

**Not even AGA games** start faster by themselves: they were made for an
A1200, but Oscar AGA with `Turbo=2` (about an A1200, a 68020 at 14 MHz)
plays its introduction at twice the pace, and runs well as an A500; Zool
AGA instead drops pictures as an A500 and wants `Turbo`. **Known games**
start at the speed tried: a list in `src/whd_resload.c` (`known_games`),
known by the Slave's file name (no extension) or `ws_Name`, in lower case
and without spaces, `_` and `-`. For now `zoolaga` (Zool AGA): `Turbo`;
`civilization(aga)` (Civilization AGA): `Turbo=8`, because as an A500 it takes
about 4 minutes to make a world.
The options and the game's `.ami68x` file count over the list.

Test: `tests/whd/turbo.s` counts the frames with the VBL and the turns of
a loop in 10 frames (44378 on an A500: 32 cycles a turn, plus the VBL)
and checks that with `Custom1=N` they are N times as many, within 5 %.
With `Custom2=0` it first waits 3 frames (a loop that changes no
register), then counts without waiting: a late game; with `Custom2=1` it
never waits. 13 cases: without the option, also with `Custom2=1`;
`Turbo` (4), `Turbo=2`, `Turbo=8`, `Turbo=1`; `Turbo=Auto` late (4
times) and without waits (A500); `Turbo` without `Custom1=4` must fail,
`Turbo=9` is refused; the file `turbo.ami68x` with `Turbo=Auto` and with
`Turbo=2`, and `NoTurbo` counting more than the file.

## 27. `SteadyColors`: the picture pulsing with the pointer

On an Amiga the sprites' colours are the registers 16-31, the same as the
playfield's colours 16-31 when there are five bitplanes. The Secret of
Monkey Island (Amiga) draws the rooms with the colours 16-31 and its
crosshair pointer is sprite 0, colour 17. At each frame the game writes
in `COLOR17` the pointer's colour, which cycles white, white, grey, dark
grey (the table 15, 15, 7, 8 of its palette), over the room's colour 1
(black or very dark blue, written when the room is loaded). So in every
room the pixels of that colour (outlines of ropes, roofs, lamps, faces)
pulse with the pointer. That is what the game does on an Amiga: the code
is the game's and the sprite has no other colours to use.

**The option `SteadyColors`** (tool type or command line, `NoSteadyColors`
to take it away) keeps the picture still: for a register 16-31 that the
game cycles, the picture uses the last value that is not of the cycle,
while the sprites see the cycle (the pointer keeps pulsing). A value is
of the cycle when the register goes back to it twice, each time within
100 frames of leaving it. Each register is followed apart for each copper
`MOVE` that writes it (a list can write it more than once a frame, as
Monkey Island's do) and for the CPU (`steady_write` in
`src/whd_display.c`). Not with AGA.

**The button** `Colours: original` / `Colours: steady` appears on the bar
(§25) the first time the game cycles a sprite colour (in Monkey Island
about frame 1244, when the pointer appears), or from the start if the
option is on. The choice is remembered in the game's `<Slave>.ami68x`
file (a line `SteadyColors=1`), as the CPU's (§26); the options count
more than the file.

A game that cycles a colour 16-31 for water or fire would see it still
with the option on: that is why it is off by default and chosen game by
game. Without the option the picture is the same as before (checked on
Monkey Island and Oscar, frame by frame).

Test: `tests/whd/steady.s` draws with five bitplanes colour 17 on the
first 100 lines and colour 1 below, with sprite 0 in front; the VBL
writes colour 17 in the copper list: `$00B` for 10 frames, then the
pointer's cycle. At frame 50: without the option the picture is white as
the sprite; with `SteadyColors`, and with the file `steady.ami68x`, the
picture stays `$00B` and the sprite white; `NoSteadyColors` counts more
than the file.

## 28. Filters and fit: the picture on a big screen

The WHDLoad mode's frame is 704 pixels wide and 568 high (PAL): all the
area a television shows, border included, two pixels a lores pixel and
two rows a line. In full screen on a 16:9 display it stays a rectangle in
the middle, with the game's black border around it and the display's
black bars at the sides; and scaled linearly it is blurred. Two buttons
on the bar (§25), and the options of the same name, choose how the frame
goes into the window or onto the screen. The frame itself does not
change: the screenshots of `AMI68X_WHDSHOT`, the states and the tests see
the same as ever.

**The fit** (`Fit=Stretch|Zoom|Frame`, the button **Fit: stretch / frame /
zoom**; *stretch* by default):

- *frame*: the whole frame, with the border and its proportions;
- *zoom*: only the game's picture, with its proportions. The picture is
  where the Amiga's display window (`DIWSTRT`/`DIWSTOP`) shows the
  bitplanes with their DMA on, and only where the fetch brings data (Toki's
  window has 32 empty pixels at the left). The union of the last 100-200
  frames counts: it grows at once, and shrinks only when a smaller picture
  stays for 100-200 frames. At a change of scene it starts afresh, so the
  new picture is in place from its first frame: when the frame is a single
  colour, or when the picture changes its size and nearly all it shows
  together (`box_scene` in `src/whd_display.c`; `AMI68X_WHDBOX=1` writes
  each change, for the tests). The black border goes and the picture takes the
  whole height; on a 16:9 display a 4:3 picture still leaves two bars at
  the sides;
- *stretch*, the default: the same picture, stretched over the whole
  window or screen, without bars (on a 16:9 the pixels become wider; in
  the window, which already has the frame's shape, it hardly shows).

**The filter** (`Filter=HD|Ultra|Super|CRT|Sharp|Smooth|Soft`, the button
**Filter: HD / ultra / CRT / sharp / smooth / soft / super**; *HD* by default):

- *super*: halfway between soft, smooth and sharp
  (`super_make` in `src/display_sdl.c`). On the picture's own pixels
  (lores ones when every pixel is two wide), a row a line of the game:
  1. the dithering melts, as on a television: a pixel of a checkerboard
     (its four neighbours one colour, its diagonals its own), of
     alternate columns or of alternate lines (the same five in a row and
     the rows or columns beside) takes half its neighbours' colour. A line
     of text one pixel thick is none of these, and stays sharp;
  2. Scale2x at half strength: a corner where two neighbours agree takes
     half their colour, not all of it, so stairs soften without becoming
     round blobs; the tests are on the game's colours, so a checkerboard
     is not taken for edges;
  3. the GPU makes it bigger by whole numbers with the nearest, then
     scales it linearly where it goes, as sharp: clean edges.
- *HD*, the default: the picture 4 times bigger with its edges rebuilt
  (`src/hd_scale.c`), then scaled linearly by the GPU where it goes. On
  the picture's own pixels (lores when every pixel is two wide), the
  dithering melts as in *super*; then each pixel becomes 4 x 4 and for
  each of its four corners the pixels around decide whether an edge cuts
  it: the colour differences along the two diagonals through it are
  weighed (brightness first, then hue), and when the edge runs along one
  more than across it, the corner is cut by a line and the part beyond
  takes the neighbour's colour. The line is at 45 degrees, or flatter
  (2:1) or steeper (1:2) when the next pixels along it agree: stairs
  become straight, curves round, flat areas stay clean. The cut is
  antialiased (16 samples a sub-pixel). No detail is invented: the edges
  the artist drew show smooth at the screen's resolution. Weighing the
  two diagonals is the idea the xBR family of filters describes; the code
  is ami68x's. The CPU does it, in bands of rows on several cores (all
  but one, left to the emulation, at most 8): about 4.5 ms a frame for a
  lores picture on one core, a little over 2 on four. So the game, and
  its sound, do not fall behind;
- *ultra*, on Windows only: the graphics card does it all, with Direct3D 11
  (`src/gpu_d3d11.c`, the passes in `src/ultra/*.hlsl`). First the colours, on
  the picture's own pixels: the dithering is recognised and melted, edges the
  artist had already softened become clean again, bands of close shades (the
  skies) become a gradient. Then the contours, straight at the window's
  pixels: for each one it is decided where the edge between the colours around
  passes, it is followed along the stairs and drawn antialiased. Last, a
  slight light follows the shades and gives volume. The code is ami68x's,
  written from scratch. SDL's renderer is the Direct3D 11 one, and the filter
  draws into its window with a state of its own (`SwapDeviceContextState`), so
  the bar and the panels work as with the others.
  Measured at 1536 x 864 on integrated Intel graphics: 3.4 to 9.1 ms a frame.
  When it takes more than 11 on average, or when the frames stay late for two
  seconds (`whd_display_late`), the filter does less: first it draws at 4
  times the picture at most and leaves the last enlargement to the card, then
  only the contours, then it gives way to HD. It is HD too where there is no
  Direct3D 11, and on Linux and macOS. Weak spots: thick foliage (The
  Settlers) becomes flakes, lettering and small details get odd edges. For
  tests: `AMI68X_GPULOG=1` writes the times, `AMI68X_ULTRA=1`...`3` fixes the
  level, `AMI68X_ULTRAMS=` the threshold. After changing a `.hlsl`, run
  `tools/ultra-shaders.py` on Windows and commit `ultra_d3d11.inc` too: the
  Windows build is made on Linux, where there is no shader compiler;
- *sharp*: each pixel made bigger a whole number of times
  with the nearest, until it is at least as big as where it goes, then
  scaled there linearly (a render target texture on the GPU): square
  pixels with clean edges, and no column wider than the others when the
  size is not a multiple. The GPU does it;
- *CRT*: a television's lines and softness. Each line of the game becomes
  2 to 6 rows, as many as fit in the height: bright in the middle
  (1 - 0.25 t²) and a dark one at the bottom, lighter where the line is
  bright (the electron beam is wider), all a little brighter (x1.2).
  Across, each pixel is mixed with its neighbours, [1 4 6 4 1] / 16: the
  dithering melts into the colours it stood for, as on an Amiga plugged
  into a TV (Cannon Fodder's grass). The CPU does it (`crt_make` in
  `src/display_sdl.c`), then the GPU scales it;
- *smooth*: the pixels' stairs rounded with Scale2x (EPX: a pixel becomes
  four, and a corner takes the colour of two neighbours that agree),
  twice for a lores picture, once for a hires one; the colours stay the
  game's. It rounds a lot: it suits clean outlines, on heavily dithered
  pictures it makes little patterns. The CPU does it (`smooth_make`);
- *soft*: scaled linearly, blurred, as before.

The cost, measured here for a 640 x 500 picture: CRT 0.8 to 1 ms a
frame, super 1.3 ms, smooth 2.4 ms, out of the 20 ms of a PAL frame; sharp and soft
only the GPU. The game does not slow down.

The mouse follows the part shown: positions in the window go back to
pixels of the frame through the crop and the scale, and the movements of
the mouse the game has taken are counted the same way (North & South).

**The two buttons hold for the game being played**, and the filter stays with
that game: it goes in its `<Slave>.ami68x` file (a line `Filter=Ultra`), as
the CPU (§26). Choosing every game's filter again takes the line away. The
file holds only what was chosen in that game. The default of every
game (from ami68x, from the Workbench, from the command line) is in
`~/.ami68x/whdload.prefs` (on Windows
`%USERPROFILE%\.ami68x\whdload.prefs`), lines `Filter=` and `Fit=`,
written by the ami68x settings window (a double click on ami68x, see the
README), with `Resume=` (§25); with no file, *HD* and *stretch*. The options count more than
both files, and with `FullScreen=Yes` the games start in full screen, as
with the option `FullScreen`. (Before, the buttons wrote the file: one
click to try changed every game after.) In full screen the bar is not there:
choose in the window, then `F12`.

**The bar** goes on more rows when the buttons do not fit, and a message
that does not fit in the last row shows on a dark strip at the bottom of
the picture.

Test: `tests/run_whd.sh` runs `steady.slave` without options (HD,
stretch), with a `whdload.prefs` (`Filter=Soft`, `Fit=Zoom`), with
`Filter=Smooth` over the file, with `Filter=sharp Fit=frame`, with a
wrong value (the usage, exit 20) and with `FullScreen=Yes` in the file; frame 50 is always the same; then it
presses the filter button and checks that the game remembers it, with what its
file already said. By hand:
Cannon Fodder CD32 in a 1920 x 1080 window with the four filters and the
three fits, Oscar AGA zoomed, the bar on two rows in a 600-pixel window
and a click on the fit (Xvfb); on Windows (Wine) the file in
`%USERPROFILE%\.ami68x` read, and not written by a click on the filter.
*Ultra*, always HD in the suite, was tried by hand on Windows.
