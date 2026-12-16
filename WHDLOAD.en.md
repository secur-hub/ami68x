[Italiano](WHDLOAD.md) | **English**

# WHDLoad in ami68x: audit and design

Status: **analysis, no code written yet.** This document compares ami68x's
architecture with what WHDLoad does and requires, and proposes how to get
there in small steps, each with its own tests.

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

## 3. Audit: supported, partial, missing

| Component | Status | Where / notes |
|---|---|---|
| 68000/68020 CPU, integer | **supported** | `cpu.c`, JIT `jit_x64.c`, tested against Musashi |
| 68881/2 FPU | partial | `fpu.inc`, in doubles (not 80-bit) |
| Supervisor mode, SR, MOVEC VBR/CACR | partial | the bits exist; no real USP/SSP swap yet |
| Exceptions through vectors | partial | only to the task's `tc_TrapCode`; not from the VBR table |
| Hardware interrupts (levels 1-6, autovectors) | **missing** | only the native OS's coroutine scheduler |
| STOP | missing | a Guru today (`op_stop`) |
| 24-bit addresses (68000) | missing | the space is 32-bit; games that dirty the high byte fail |
| Self-modifying code | **supported** | `smc_write`, in 256-byte pages |
| Memory map | partial | 2 MB chip RAM from `$0` (fits BaseMem); fast RAM at `$40000000` (fits ExpMem); but today chip RAM also holds the native OS's structures |
| Custom registers `$DFF000` | missing | only VPOSR/DENISEID, read-only |
| CIA A/B (timers, keyboard, joystick, TOD) | missing | |
| Copper, bitplanes, sprites, Denise | missing | graphics today is the native graphics.library |
| Blitter | missing | |
| Paula audio DMA | missing | there is a mixer (`audio.c`) for audio.device/AHI, reusable |
| Floppy DMA/MFM | not needed | with WHDLoad the data comes through `resload_DiskLoad` |
| Hunk loader | **supported** | `hunk.c`, with bounds checks |
| Slave parser | missing | |
| `resload` tower and dispatcher | missing | the line-A mechanism already exists |
| Game files from the host | partial | `os_dos.c` reads/writes files; needs the "only inside the game's folder" boundary |
| Disk images | partial | ADF/HDF with a filesystem (`adffs.inc`); `DiskLoad` only wants offset/length from `disk.N` |
| Decrunchers (RNC, Imploder, CrunchMania, TPWM) | missing | the QA suite has test files |
| Patch lists (`resload_Patch`) | missing | format in `whdload.i` (lines 596-700) and in the autodoc |
| Host window, keyboard, mouse | **supported** | `display_sdl.c`: `disp_present`/`disp_present_rgb` suit one frame at a time |
| Quit (QuitKey) and restore | missing | easy if the game runs in a process of its own |
| Kickstart / kickemu | missing | needs an original Kickstart ROM from the user |
| AGA | missing | later |

## 4. Proposed architecture

A WHDLoad game does **not** run inside the native Workbench: under WHDLoad
the operating system is off anyway. It becomes a **second mode of ami68x**,
in a process of its own:

```
ami68x --whdload Games/IK+/IK+.slave       (or an icon with Default Tool WHDLoad)
```

```
src/whdload/  (new files)
  slave.c      Slave parser and validation, --whdinfo diagnostic command
  resload.c    resload tower (line-A + RTS) and dispatcher, call tracing
  wfiles.c     files and disk images, only inside the game's folder
  patch.c      patch list engine (PLCMD_*), with a log of what changed
  decrunch.c   RNC1/2, Imploder, CrunchMania, TPWM
src/chipset/  (new files)
  custom.c     $DFF000 registers, DMACON, INTENA/INTREQ, interrupts to the CPU
  cia.c        CIA A/B: timers, ICR, serial keyboard, joystick ports, TOD
  copper.c, denise.c (bitplanes, sprites, colours -> RGB frame per line)
  blitter.c, paula.c (audio DMA -> audio.c's mixer)
  frame.c      clock: PAL lines (313 x 227 colour clocks), CPU budget per line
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
| `resload_Protect*`, `ProtectSMC` | 30+ | later (needs checks on every access) |
| `resload_VSNPrintF`, `Log` | - | M2 |
| `resload_ReadJoyPort` | 1 | M5 |
| `resload_LoadKick`, `Delta`, `GetCustom` | - | later |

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
  on every access; better left for later.
- **Kickemu**: games that ask for `kick13`/`kick31` want an original ROM;
  ami68x cannot provide one.

## 7. Roadmap in small commits

| | Content | Tests |
|---|---|---|
| **M1** | `slave.c`: parser and validation; `ami68x --whdinfo Game.slave` prints version, flags, BaseMem, ExpMem, entry point, names, keys | `QA.Slave` and `readjoyport.slave` from the DEV package; truncated files, wrong ID, offsets outside the file, absurd BaseMem, several hunks, relocations |
| **M2** | `--whdload` mode without chips: memory, resload tower, dispatcher with tracing (`AMI68X_WHDTRACE`), the functions in the table above | QA tests for files, patches, CRC16, Relocate, Examine; results checked against the expected ones in `qa.asm` |
| **M3** | decrunchers | the QA suite's `good.*`, `bad.*`, `100.*`, `alien.*` files |
| **M4** | CPU: SSP/USP, interrupts and autovectors, STOP, exceptions through the table, `WHDLF_Emul*` flags, 24-bit | new CPU tests in `tests/cputest.c` |
| **M5** | `custom.c` + `cia.c`: 50 Hz VBL interrupt, CIA timers, keyboard, QuitKey, `ReadJoyPort` | test Slaves written by us (vasm already runs under ami68x) |
| **M6** | copper, bitplanes (lowres/hires, 1-6 planes, EHB, HAM), sprites, SDL frame | `readjoyport.slave` visible; screenshots compared |
| **M7** | blitter (minterms, lines, fill), Paula audio DMA, joystick and mouse | test Slaves for blitter and audio |
| **M8** | first real game or demo; compatibility matrix; `WHDLoad` icons from the Workbench | a game chosen among those with freely distributable data |
| later | AGA, JIT in WHDLoad mode, `resload_Protect*`, kickemu with the user's ROM | |

M1-M3 need no custom chips and already give a tested subsystem. M4-M7 are
the bulk. I propose starting with M1.
