[Italiano](README.md) | **English** · [Release notes](RELEASES.md) · [WHDLoad](WHDLOAD.en.md)

<p align="center"><img src="dist/logo/ami68x.png" width="200" alt="ami68x"></p>

# ami68x — Run Amiga Native on Windows and macOS X on Intel

ami68x runs AmigaOS 68k programs (*hunk* executables) directly on Windows, macOS and Linux (x86-64), and runs games and demos
installed with WHDLoad too ([further down](#whdload-games-and-demos)).
It does not emulate a whole Amiga the way UAE does: it works like Rosetta on the Mac.

* the **program's 68k code** is translated into native x86-64 code (JIT);
* **operating system calls** (exec, dos, utility, math…) are not
  emulated: they reach C implementations that directly use the host's files,
  memory and terminal.

```
  Amiga program (68000/68020/68881)
          │  jsr -48(a6)   ← Write() of dos.library
          ▼
  ┌──────────────────────┐     ┌────────────────────────────────┐
  │ traduttore 68k→x86-64│     │ AmigaOS nativo (C)             │
  │  decodifica 1 volta  │────▶│  exec: memoria, liste, segnali │
  │  blocchi + cache     │ trap│  dos: file, lock, ReadArgs…    │
  │  JIT, chaining, IBTC │line-A│  utility, math (libm host)    │
  └──────────────────────┘     └────────────────────────────────┘
          │                                │
          ▼                                ▼
      CPU x86-64                    filesystem / terminale Linux
```

## With a double click: the settings window

![The ami68x settings window](docs/settings.png)

With no arguments (a double click on the icon of `ami68x.exe`, or `ami68x`
alone) ami68x opens the **ami68x settings** window, where you choose:

* the **Workbench disk**: an HDF with AmigaOS installed (like the one made by
  `tools/crea-hdf-wb31.py`: it starts with `-M DH0=… DH0:`) or the Workbench
  3.1 floppy as an ADF (it starts with `libs/workbench.library` next to
  ami68x);
* the **Work: folder**: its `.adf` and `.hdf` files become disks in drives;
  empty, it is ami68x's folder;
* the **Kickstart ROMs folder** with the ROMs you own, for the WHDLoad games
  that ask for one (it is added to `AMI68X_KICKSTARTS`);
* the **Workbench icons**: the disk's own, NewIcons (`NewIcons46.lha`, in the
  zip) or GlowIcons (`StandardGlowIcons.lha` beside ami68x or in
  `DH0:Icone`, with NewIcons as the fallback). GlowIcons is not in the zip:
  it is a collection by many authors and its readme does not allow passing
  it on; choosing it, if it is missing, the window offers to download it
  from Aminet and puts it beside ami68x;
* what to do when a game starts and has a **saved state**: ask, go on from
  there or start from the beginning;
* how the **WHDLoad games** look: filter, format and full screen, in the same
  file `whdload.prefs` (`FullScreen=Yes` starts the games in full screen,
  as the option `FullScreen` does). It is the default of every game,
  started from here, from the Workbench or from the command line: with no
  file, the *HD* filter and the *stretch* fit.

**Choose...** opens the system's dialog (Explorer on Windows, the Finder on
macOS, zenity or kdialog on Linux); files and folders can also be dropped
onto the window, onto the right field (an `.hdf` or `.adf` goes to the
Workbench by itself, a folder to Work:). A right click on a value goes back.
**Start the Workbench** (or Enter) saves and starts it; **Start a game...**
saves and starts a WHDLoad game, chosen or dropped (its `.slave`, its
icon or its `.lha` archive); **Quit** (or Esc) closes without starting anything.

With the box *Start the Workbench at once next time* (ticked by default),
from the next double click on the Workbench starts directly, without the
window. To come back to the settings: hold **Shift** while ami68x starts
(Windows and macOS), or `ami68x --settings` (also `--impostazioni`). The
choices are in `~/.ami68x/ami68x.prefs` (on Windows
`%USERPROFILE%\.ami68x\ami68x.prefs`), lines `Workbench=`, `Work=`,
`Kickstarts=`, `Icons=` and `AutoStart=`.

A disk with no Workbench (no `C/LoadWB`, or not an AmigaDOS disk: a
damaged or incomplete file, or a game that boots by itself from the floppy)
the window says so at once with a message, when you choose it, when you
drop it and when you press **Start the Workbench**. Started with a double
click, with no console, ami68x writes its messages into
`~/.ami68x/ami68x.log` (and a game started from the Workbench into
`~/.ami68x/whdload.log`); when the Workbench or a game stops with an error
(a code of 10 or more), a window shows the last lines. On Windows a game
started from the Workbench no longer opens a console window behind it.
Holding Shift at start, the settings window comes in front of the
others.

### Double click on .adf, .hdf, .slave and .lha

On Windows the **Open them with ami68x** button (the *.adf .hdf .slave .lha*
row of the settings) makes a double click open these files with ami68x,
with their name and ami68x's icon. The `.lha` (and `.lzh`) archives it takes
only when no other program opens them already: with WinRAR or 7-Zip the
double click stays theirs, and ami68x is in *Open with* and in **Open with
ami68x**. It also adds **Open with
ami68x** to the right-click menu of every file (on Windows 11 under *Show
more options*) and ami68x to **Send to**, for the Amiga programs, which have
no extension. All of it is in `HKEY_CURRENT_USER`: no administrator is
needed, and **Remove the association** takes it away. If another program
(WinUAE, for example) was already chosen for `.adf` files, Windows may keep
using it: right click, *Open with*, *Choose another app*, ami68x, *Always*.
The same files can also be dropped onto the icon of `ami68x.exe` (and on
every system: `ami68x disk.adf`, `ami68x Game.slave`, `ami68x Game.lha`).

What happens:

* a **Slave** (`.slave`, or the `.info` icon of a WHDLoad game) starts the
  game, as `--whdload` does;
* the **LhA archive of a WHDLoad game** (`.lha` or `.lzh`, as downloaded from
  the Internet) is unpacked once into `~/.ami68x/WHDLoad/<name>` (on Windows
  `%USERPROFILE%\.ami68x\WHDLoad\<name>`) and the game starts from there:
  from its icon, when there is one, so that its tool types count, otherwise
  from its Slave. The next times it starts at once; the archive is unpacked
  again only when it changes (another version), over the folder of before,
  and the game's saves stay. An archive with no Slave (a program, not a
  game): ami68x asks whether to unpack it into a folder beside the archive,
  then opens it;
* a **disk with the Workbench** (an `.adf` or `.hdf` with `C/LoadWB`) starts
  as the Workbench; so do the program floppies with the `LoadWB` of 1.2 or 1.3
  (Deluxe Paint IV);
* **another disk** (data, programs) goes into the Workbench of the settings,
  in `DF1:` (or `DF0:` when the Workbench is an HDF) or in `DH1:`; several
  files together all go in; with no Workbench chosen the settings window
  opens, and the disk waits there;
* a **floppy that is not AmigaDOS** (a game or a demo that boots by itself)
  is refused with a message: ami68x does not emulate a whole Amiga, the
  games run installed with WHDLoad;
* an **Amiga program** (from *Send to*, or dropped onto the icon) starts as
  from the CLI; its black window stays open until a key is pressed, so what
  it wrote can be read.

## WHDLoad games and demos

| Oscar AGA (A1200), with the window's bar | The Addams Family |
|---|---|
| ![Oscar AGA with the window's bar](docs/whd-toolbar.png) | ![The Addams Family](docs/whd-addams.png) |

| North & South (the user's Kickstart 1.3) | Italian Another World: the code wheel (the user's Kickstart 1.3) |
|---|---|
| ![North & South](docs/whd-northsouth.png) | ![Another World](docs/whd-anotherworld.png) |

| The Settlers: the intro (the user's Kickstart 1.3) | The Settlers: the game |
|---|---|
| ![The Settlers, the intro](docs/whd-settlers-intro.png) | ![The Settlers, the game](docs/whd-settlers.png) |

Games and demos installed with WHDLoad (the directory with the Slave, the
data and the icon, as the installs from whdload.de) start in ami68x without
WHDLoad: the resload functions, the CPU on the cycles of a real 68000, the
custom chips (copper, bitplanes, sprites, blitter, Paula audio) and the
CIAs are ami68x's own. WHDLoad's code is not needed and not included. All
324 tests of the WHDLoad QA suite pass. The design and every detail are in
[WHDLOAD.en.md](WHDLOAD.en.md).

```sh
ami68x --whdload OscarAGA/OscarAGA.Slave        # the Slave
ami68x --whdload OscarAGA/OscarAGA.info         # the icon: its tool types are the options
ami68x --whdload Game.slave Data=game.lha Custom1=1 NTSC
ami68x --whdinfo Game.slave                     # what it asks for: memory, keys, Kickstart
```

On Windows `ami68x --whdload C:\Games\OscarAGA\OscarAGA.Slave`, or a
double click on the game's icon from the Workbench, on an HDF or an ADF
too: the game opens in its own window.

**The window's bar.** At the top of the game's window there are **Save
state**, **Load state**, **Full screen (F12)** and **CPU: A500**, which
switches to **CPU: Auto** (the 68000 four times as fast only when the
game is late) and to **CPU: x4 (Turbo)** (always), as with an accelerator
board, for games that are jerky on an A500 (The Secret of Monkey Island:
from 6 to 15 pictures a second). The choice is remembered for each game,
in a file next to the Slave (`SecretOfMonkeyIslandIt.ami68x`). For games
that make the picture pulse with the pointer (in Monkey Island, as on an
Amiga, the pixels of one of the room's colours pulse with the cursor)
**Colours: original** appears too, which switches to **Colours: steady**.
**Filter** chooses how the picture looks: *HD* (the default: the edges
rebuilt, smooth at the screen's resolution), *ultra* (Windows only: contours,
shades and light redrawn by the graphics card; HD where it cannot), *super*
(the dithering melted, the pixels' stairs softened but not rounded, clean
edges), *CRT* (a television's lines and softness), *sharp* (clean pixels), *smooth* (the pixels' stairs rounded,
Scale2x) and *soft* (blurred); **Fit** chooses how much of the screen it
takes: *stretch* (the default: the game's picture over the whole screen,
without border or bars), *frame* (the whole picture, with the border)
and *zoom* (only the game's picture, with its proportions). The two
buttons change only the game being played, and the filter is remembered for
that game, as the CPU is; the default of every game
(*HD* and *stretch*, unless you change it) is in the settings window
(`~/.ami68x/whdload.prefs`). Choose in the window, then `F12` for full
screen ([WHDLOAD.en.md](WHDLOAD.en.md), §28). In full screen the bar goes
away.

**The saved states.** Each game has **six slots**. **Save state** and **Load
state** pause the game and open a panel under the button with the picture,
the date and the time of each state. Choose with the mouse, with the arrows
and `Enter`, with the keys `1`-`6` or with the joypad; `Esc` or a click
outside closes it. An empty slot is saved to at once; to replace a state or
to load one the panel asks first. In full screen, or when the game has the
mouse, `Shift+F12` (save) and `Shift+F11` (load) open it.

When a game with a saved state starts again, ami68x asks whether to
**resume from the last state** or start from the beginning. With the box
"Always do this, for every game" it does not ask any more; to change your
mind there is the settings window ("Saved state at the start") or, for one
game only, the option `Resume=Ask`, `Resume=Yes` or `Resume=No`.

The state (memory, CPU, chips, CIAs, copper, audio) goes to a file next to
the Slave (`OscarAGA.state`, then `OscarAGA.2.state` ... `OscarAGA.6.state`);
a game started from a disk image takes it back onto the image at the end.
The files the game writes itself (high scores, saved games) stay apart. A
state of another game or of another version of ami68x is refused, and the
game goes on.

![The four filters on Cannon Fodder CD32, at 1920 x 1080: sharp, CRT, smooth, soft](docs/whd-filtri.png)

![Oscar AGA: super, smooth, sharp, soft](docs/whd-super.png)

| Key | What it does |
|---|---|
| `F12` or `Alt+Return` | full screen (at 50 Hz, when the display allows it) and back to the window |
| `F11` | frees the mouse the game has taken, to reach the bar's buttons; a click in the window takes it again |
| the Slave's quit key (`F10` when it names none; `Num *` for Another World) or closing the window | quits the game; `QuitKey=` changes it |
| arrows, `Ctrl`, right `Alt` | joystick, fire and second button: always on Windows, elsewhere with the `JoyKeys` option; `NoJoyKeys` leaves them to the keyboard |
| gamepad | joystick, or 7-button CD32 joypad |
| mouse | the Amiga mouse on port 0 |

**Options**, as the icon's tool types or on the command line: `AGA` and
`ECS` (the machine; usually the Slave or its name chooses it), `NTSC` and
`PAL`, `FullScreen`, `Blend` (for 60 Hz displays), `Turbo` or `Turbo=2`...`8`
(the faster CPU, from the start), `Turbo=Auto`, `NoTurbo`, `SteadyColors` (the picture still), `Filter=HD|Ultra|Super|CRT|Sharp|Smooth|Soft`, `Fit=Stretch|Zoom|Frame`, `Resume=Ask|Yes|No` (the saved state at the start), `JoyKeys` and
`NoJoyKeys`, `QuitKey=`, `Custom1=` ... `Custom5=`, `Data=` (a directory or
a LhA/Zip archive), `PreLoad`, `NoWriteCache`, `SavePath=`.

**Kickstart.** Slaves that ask for the Kickstart (kickemu, as North & South
and Another World) use the user's ROM, from `~/.ami68x/Kickstarts` (on
Windows `%USERPROFILE%\.ami68x\Kickstarts`), from a directory named with
`AMI68X_KICKSTARTS` or from the Workbench's `DEVS:Kickstarts`. WHDLoad's
name (`kick34005.A500`) and Amiga Forever's (`amiga-os-130.rom`, encrypted
with `rom.key` too) both work. ami68x contains no Kickstart and downloads
none.

**Tried**: The Addams Family, Oscar AGA, North & South, Another World (the
Italian one asks for the code wheel: the Slave removes it only from the
French and English versions), Cannon Fodder CD32, The Secret of Monkey Island (Italian), the demos "Announce" by Lemon, "Electrons at
Work" by TEK, "Coma" by Rebels, "Elysium" by Sanity, "Captured Dreams" by
TBL (AGA). The machine: OCS, ECS and AGA (8 planes, 256 colors in 24 bits,
HAM8, wide sprites, scan doubling), PAL and NTSC, 31 kHz modes; RNC,
Imploder, TPWM, Crunch-Mania decrunchers; `resload_Delta`;
`resload_Protect*`. Scrolling is smooth: on a 50 or 100 Hz display the
emulation follows the vertical sync, on a 60 Hz display full screen goes
to 50 Hz. `AMI68X_WHDSTATS=1` prints speed, late frames and audio on
quitting.

### Workbench games

| MiniArcanoid, WBsteroids and Workbench Army (Aminet), in Workbench windows |
|---|
| ![MiniArcanoid, WBsteroids, Workbench Army](docs/wb-giochi.png) |

These games do not use WHDLoad: they run in a Workbench window but read
the mouse and the joystick on the CIAs themselves and open
lowlevel.library. ami68x serves them outside the WHDLoad mode too (see
"CIAs, game ports and Workbench games" further down).

## Windows: Intuition on SDL

Programs with a graphical interface open native windows on the desktop, just
as Rosetta did with the Mac Toolbox. These images come from Amiga programs
written with the official NDK 3.2 headers, compiled by vbcc (which itself
runs under ami68x) and executed by ami68x:

| Workbench window (`tests/vbcc/finestra.c`) | 32-colour custom screen (`tests/vbcc/schermo.c`) |
|---|---|
| ![finestra](docs/finestra.png) | ![schermo](docs/schermo.png) |

| Menus with submenus and checkmark items (`tests/vbcc/menu.c`) | GadTools gadgets (`tests/vbcc/gadtools.c`) |
|---|---|
| ![menu](docs/menu.png) | ![gadtools](docs/gadtools.png) |

| ASL file and font requesters (`tests/vbcc/asl.c`) |
|---|
| ![asl](docs/asl.png) |

| Fonts from disk with diskfont.library (`tests/vbcc/font.c`) | Overlapping windows on a custom screen (`tests/vbcc/livelli.c`) |
|---|---|
| ![font](docs/font.png) | ![livelli](docs/livelli.png) |

| `CON:` console window (`tests/vbcc/console.c`) | 24-bit RTG screen with cybergraphics.library (`tests/vbcc/rtg.c`) |
|---|---|
| ![console](docs/console.png) | ![rtg](docs/rtg.png) |

| ILBM, PNG and GIF images and an 8SVX sound with datatypes.library (`tests/vbcc/datatipi.c`) |
|---|
| ![datatypes](docs/datatypes.png) |

* **Workbench windows → native windows.** Each window has its own
  surface, and the frame and system gadgets (close, depth,
  resize) are drawn by ami68x. The native window has no host
  frame: you only see the Amiga window, which is moved by dragging its
  title bar, resized with the gadget at the bottom right
  (`IDCMP_NEWSIZE`) and brought in front of or behind the others with the depth gadget.
  With `AMI68X_HOSTFRAME=1` the windows get the host frame back.
* **Pop-up menus next to the pointer**: with the right button, in the
  window where it is pressed, a column with the menu titles appears under the
  pointer and the items of the title being pointed at open beside it (as the
  Workbench pop-up menu utilities used to do); a quick click leaves the menu open
  and the next click makes the choice. They are always-on-top host windows,
  so they are not clipped by the window's edges and they stay within the
  visible part of the desktop. With `-b` (or `AMI68X_MENUS=bar`) you go back to the
  menu bar above the window's title bar. Windows opened with
  `WA_NewLookMenus` (the Workbench) have the white AmigaOS 3 menus; the others
  (Ed, programs for 2.0) have the dark ones with the screen's `BlockPen`/`DetailPen`
  pens, as on an Amiga.
* **MagicMenu**: while the commodity MagicMenu is running (and enabled:
  Exchange can turn it off) the menus, still drawn by ami68x, follow its
  preferences: pull-down, pop-up or by where the pointer is; button held down
  or sticky menus, opening delay; standard, old 3D or multicolour 3D look with
  its colours, frames, shadow, separators, arrows, centring on the entry
  chosen last, background picture; keyboard (its hotkey, Right Amiga + Right
  Alt, then the cursor keys, Return, Esc). *Use*, *Save* and *Test* in
  MagicMenuPrefs take effect at once. Transparency and the soft shadow are
  there on 15 to 32-bit screens, not on the Workbench. To have it at every
  start MagicMenu must be in `SYS:WBStartup`.
* **Custom screens** (`OpenScreen`/`OpenScreenTagList`, up to 256 colours,
  palette with `SetRGB4`/`LoadRGB4`/`SetRGB32`/`LoadRGB32`): each screen is a
  native window and its windows (backdrop/borderless ones too) are drawn
  inside it.
* **IDCMP**: mouse (buttons, movement with `REPORTMOUSE`), keys
  (`VANILLAKEY`, `RAWKEY` with Amiga raw codes and qualifiers), gadgets,
  `INTUITICKS`, activation/deactivation, resizing. Messages
  arrive on the window's `UserPort` as on a real Amiga, and `Wait()`,
  `WaitPort()`, `GetMsg()`, `Delay()` and `WaitTOF()` run the host's event
  loop.
* **graphics.library**: `Move`/`Draw`/`PolyDraw`, `RectFill`, `WritePixel`/
  `ReadPixel`, `Text` (JAM1/JAM2/COMPLEMENT/INVERSVID, bold and
  underlined), `DrawEllipse`, filled areas (`AreaMove`/`AreaDraw`/
  `AreaEllipse`/`AreaEnd`), `ScrollRaster`, `SetRast`, planar BitMaps
  (`AllocBitMap`, `InitBitMap`, off-screen drawing) and blits (`BltBitMap`,
  `BltBitMapRastPort`, `ClipBlit` with minterms), `WritePixelArray8`, pens and
  palette, `WaitTOF` at 50 Hz.
* **Menus**: while the right button is held down the menus appear (pop-up, or the
  bar with `-b`), along with the drop-down and the submenus; on release `IDCMP_MENUPICK` arrives with the standard
  menu/item/subitem number (or `MENUNULL`). Checkmark items (`CHECKIT`,
  `MENUTOGGLE`, `MutualExclude`), disabled items and menus, separators,
  Right Amiga + key shortcuts (`COMMSEQ`; on the host the Win/Cmd key or
  AltGr), `ItemAddress`, `OnMenu`/`OffMenu`. Hand-written `Menu`/`MenuItem`
  structures and GadTools menus (`CreateMenusA`, `LayoutMenusA`,
  `FreeMenus`, `GT_GetIMsg`...) work the same way.
* **GadTools gadgets**: `CreateContext`, `CreateGadgetA`, `FreeGadgets`,
  `GT_SetGadgetAttrsA`/`GT_GetGadgetAttrsA`, `GT_RefreshWindow`,
  `DrawBevelBoxA`, `GT_FilterIMsg` and all the kinds: `BUTTON`, `CHECKBOX`,
  `CYCLE`, `MX`, `STRING`, `INTEGER`, `SLIDER` (with formatted level),
  `SCROLLER` (with arrows), `LISTVIEW` (scrolling, selection, `ShowSelected`),
  `PALETTE`, `TEXT`, `NUMBER`. Labels with `PLACETEXT_*` and `_`
  underlining, disabled gadgets in ghosted grey, `IDCMP_GADGETUP`/`GADGETDOWN`/
  `MOUSEMOVE` with the `Code` that GadTools sets (state, item, level); Tab moves
  to the next text field.
* **Multitasking**: each exec task runs in a host coroutine with its
  own C stack and its own 68k CPU state; the scheduler switches tasks
  in `Wait`, `Delay`, in timer I/O and every 20 ms on entry to
  library functions (not under `Forbid`). `AddTask`/`RemTask` work
  (and therefore amiga.lib's `CreateTask`), as do `Signal`/`Wait` and messages between
  tasks, `FindTask` by name, `CreateNewProc` (all the main `NP_` tags,
  `NP_ExitCode`, `Exit()` in the child) and `CreateProc`, `SystemTagList` with
  `SYS_Asynch` and the mini-shell's `Run` command. timer.device is
  asynchronous: `SendIO` replies when the time expires, with `CheckIO`, `WaitIO` and
  `AbortIO`. Test: `tests/vbcc/processi.c`.
* **68k libraries and devices from disk**: if `OpenLibrary` asks for a library
  that ami68x does not implement in C, it loads it from `LIBS:` (then `PROGDIR:libs/`,
  `PROGDIR:` and `libs/` in the current directory) as ramlib does: `LoadSeg`,
  RomTag search, `InitResident` (with `RTF_AUTOINIT`: `MakeLibrary`,
  `InitStruct`, absolute or relative vectors, init routine) and then its
  `Open()`. The library's code is translated just like the program's.
  The same goes for `OpenDevice` with `DEVS:`, `DoIO`/`SendIO`/`CloseDevice`,
  as long as the device completes requests without a task of its own. Tests:
  `tests/vbcc/provalib.s` and `provadev.s`, written in 68k assembler and
  assembled with vasm under ami68x.
* **BOOPSI**: `MakeClass`/`AddClass`/`FreeClass`, `NewObjectA`,
  `DisposeObject`, `SetAttrsA`, `GetAttr`, `SetGadgetAttrsA`,
  `DoGadgetMethodA`, `NextObject`, `ObtainGIRPort`, `PointInImage`. Classes and
  objects have the real structures in memory (`IClass`, `_Object`), so
  68k code can create subclasses with its own dispatcher and use
  amiga.lib's `DoMethod`/`DoSuperMethod`. The system classes are written
  in C: `rootclass`, `imageclass`, `frameiclass`, `sysiclass`,
  `fillrectclass`, `itexticlass`, `gadgetclass`, `buttongclass`,
  `frbuttonclass`, `propgclass`, `strgclass`, `groupgclass`, `icclass`,
  `modelclass`, with
  `ICA_TARGET`/`ICA_MAP` notifications and `IDCMP_IDCMPUPDATE`. Custom gadgets
  in windows receive `GM_RENDER`, `GM_HITTEST`, `GM_GOACTIVE`,
  `GM_HANDLEINPUT` (mouse, keys and timer events while they are active, with
  `GMR_REUSE`) and `GM_GOINACTIVE`; `DrawImage`/`DrawImageState` also draw
  BOOPSI images. Test: `tests/vbcc/boopsi.c`.
* **Console windows**: `CON:` and `RAW:` open a real window
  (`CON:x/y/larghezza/altezza/titolo/opzioni`, i.e. x/y/width/height/title/options, with `CLOSE`, `WAIT`, `NOSIZE`)
  that understands the Amiga console control codes: CR, LF, BS, TAB, FF,
  CSI cursor movements and erasures, SGR colours and styles
  (bold, italic, underlined, inverse, pens 0-7), the window status
  request (`CSI 0 q`) and the cursor position request (`CSI 6 n`). In
  `CON:` the line is typed and edited in the window and reaches the program
  on Return; in `RAW:` or after `SetMode(fh, 1)` individual keys arrive, with
  arrows and function keys as CSI sequences. Ctrl-C sends the break
  signal, Ctrl-\ and the close gadget give end of file; `WaitForChar`
  works too. With `AMI68X_CONSOLE=terminal` (or without a display) `CON:`
  stays the terminal. Test: `tests/vbcc/console.c`.
* **console.device on a program's window** (units 0, 1 and 3 with
  `io_Data` = the window, as MEmacs and Ed do): there is the `ConUnit` with
  cursor and dimensions, `CMD_WRITE`, `CMD_READ` (asynchronous too, with `SendIO` and
  `AbortIO`), `CMD_CLEAR` and the keymap with `CD_ASKKEYMAP`. In raw mode a
  key that types a character arrives only once (the host delivers both the
  key and the text).
* **console.device as a library** (`OpenDevice` with unit `CONU_LIBRARY`):
  `RawKeyConvert` with a USA keymap (Shift, Caps Lock, Ctrl, CSI sequences for
  arrows, function keys and Help) and `CDInputHandler`; `layers.library` (the
  windows are host surfaces, so locks and clipping are not needed) and
  `locale.library` with the character classification functions.
* **Layered custom screens**: each window on a custom screen draws
  into its own backing store and the visible screen is recomposed from its
  background layer (title bar, the screen's RastPort) plus the windows
  in depth order, as with smart refresh windows: covered content
  is not lost. Windows are dragged by the title bar,
  resized with the sizing gadget and change depth with the depth
  gadget or with `WindowToFront`/`WindowToBack`/`MoveWindowInFrontOf`;
  `MoveWindow`, `SizeWindow` and `ChangeWindowBox` work here too.
* **RTG graphics (cybergraphics.library)**: a screen opened with
  `SA_Depth` above 8 (15, 16, 24, 32) or with an RTG mode is truecolor: each
  pixel has its own 24-bit colour, pens go through the palette at drawing
  time (changing the palette afterwards does not recolour what has already been drawn,
  as on a real graphics card) and the native window shows the colours
  directly. There are 16 modes (from 320×240 to 1024×768, at 8, 16, 24 and 32 bits) for
  `BestCModeIDTagList`, `AllocCModeListTagList`, `IsCyberModeID`,
  `GetCyberIDAttr` and `GetVPModeID`; `WritePixelArray`/`ReadPixelArray`
  (RGB, RGBA, ARGB, LUT8, GREY8, RAW), `WriteLUTPixelArray`,
  `ScalePixelArray`, `WritePixelArrayAlpha`, `BltTemplateAlpha`,
  `ReadRGBPixel`/`WriteRGBPixel`, `FillPixelArray`, `InvertPixelArray`,
  `MovePixelArray`, `DoCDrawMethodTagList`, `GetCyberMapAttr`.
  An `AllocBitMap` deeper than 8 bits (or a friend of a truecolor bitmap)
  creates an ARGB32 chunky bitmap in guest memory: `LockBitMapTagList` gives its
  address and the program writes into it directly; blits between RTG bitmaps,
  windows and planar bitmaps convert the colours. Locking the screen's
  `BitMap` gives a copy of what is visible, and `UnLockBitMap` puts the changed
  pixels back into the layer (window or background) that shows them. `CModeRequestTagList`
  does not open a requester: it picks the first suitable mode or the one given by
  `AMI68X_CGX_MODE` (e.g. `800x600x24`). RTG bitmaps are always ARGB32,
  even in 15/16-bit modes.
* **Sound**: a mixer on the host (SDL, 16-bit stereo, linear
  resampling) plays everything that follows, all together.
  * `audio.device`: Paula's four channels (0 and 3 on the left, 1 and 2 on the
    right) with real period and volume. Channel allocation (also
    at `OpenDevice` and with precedence), `CMD_WRITE` with cycles (including
    infinite ones), `ADIOF_PERVOL`, `ADIOF_WRITEMESSAGE`, `ADCMD_PERVOL`,
    `ADCMD_FINISH`, `ADCMD_WAITCYCLE`, `CMD_STOP`/`CMD_START`/`CMD_FLUSH`/
    `CMD_RESET`, `ADCMD_FREE`, `AbortIO`. Requests complete when the
    sound has really finished: `DoIO` waits, `SendIO`/`BeginIO` reply
    on the port.
  * `ahi.device` as a device (`CMD_WRITE` at 8/16/32 bits mono and stereo,
    frequency, volume, position, `ahir_Link` for gapless double
    buffering) and as a library: `AHI_AllocAudioA` with channels, sounds, sound
    and player hooks, `AHI_LoadSound`, `AHI_SetSound`/`SetFreq`/`SetVol`
    immediate or on the next round, `AHI_PlayA`, `AHI_ControlAudioA`,
    `AHI_GetAudioAttrsA`, `AHI_BestAudioIDA`, the audio mode requester.
    The hooks run in the program's task when it calls the system
    (on a real Amiga they run in an interrupt).
  * The sound card: the driver SDL picks (WASAPI on Windows), else the
    others in turn (DirectSound, winmm); with no console the log
    (`ami68x.log`, `whdload.log`) says which one plays, or why none does.
  * Without a sound card the mixer runs in real time on its own thread;
    `AMI68X_AUDIO_WAV=file.wav` saves the output (that is how the tests check it),
    `AMI68X_AUDIO=none` discards it.
* **DOS packets**: `DoPkt`, `SendPkt`, `WaitPkt`, `ReplyPkt`, and a
  `PutMsg` of a packet to the filesystem port (`fh_Type`) as
  asyncio.library does: `ACTION_READ`, `ACTION_WRITE`, `ACTION_SEEK`,
  `ACTION_END`, `ACTION_FLUSH`, `ACTION_IS_FILESYSTEM`.
* Native **iffparse.library**: reading with `ParseIFF` in SCAN and
  STEP mode, `PropChunk`, `StopChunk`, `CollectionChunk`, `StopOnExit`,
  `FindProp`, `FindCollection`, `CurrentChunk`, `ParentChunk`,
  `ReadChunkBytes`/`Records`; writing with `PushChunk` (also with unknown
  size, fixed up on close), `WriteChunkBytes`, `PopChunk`; DOS streams
  (`InitIFFasDOS`) or program hooks (`InitIFF`); local items. No
  clipboard.
* **datatypes.library**: `picture.datatype`, `sound.datatype` and
  `text.datatype` are BOOPSI subclasses of `datatypesclass` (which is a
  gadget), with one subclass per format: ILBM (ByteRun1, EHB, HAM6/HAM8,
  24-bit deep ILBMs), PNG (with libpng), GIF, BMP; 8SVX (Fibonacci delta
  too) and WAV; `ascii.datatype` for text files (`TDTA_Buffer`,
  lines and columns as scrolling units, `DTA_Title`) and
  `amigaguide.datatype` for AmigaGuide documents (see below). Files are
  decoded on the host. `NewDTObjectA` (from file, from
  memory or empty), `GetDTAttrsA`/`SetDTAttrsA` (`PDTA_BitMapHeader`,
  `PDTA_ColorRegisters`, `PDTA_CRegs`, `PDTA_NumColors`, `PDTA_BitMap`,
  `PDTA_DestBitMap` for the screen after `DTM_PROCLAYOUT`, `SDTA_Sample`,
  `SDTA_Period`, `SDTA_VoiceHeader`...), `AddDTObject` and
  `RefreshDTObjects` (the image is drawn in the window, scrollable with
  `DTA_TopVert`/`TopHoriz`; a sound shows its waveform and plays on
  click), `DTM_TRIGGER` with `STM_PLAY`/`STM_STOP` and an end signal,
  `DTM_DRAW`, `PDTM_READPIXELARRAY`/`WRITEPIXELARRAY`, `ObtainDataTypeA`,
  `GetDTMethods`, `GetDTTriggerMethods`, `GetDTString`. On palette
  screens colours go to the nearest pen; on RTG screens they stay
  24-bit.
* **Regions and clipping**: `NewRegion`, `OrRectRegion`, `AndRectRegion`,
  `XorRectRegion`, `ClearRectRegion`, the region-to-region operations, and
  layers.library's `InstallClipRegion` with real clipping of all drawing.
* **Classic proportional gadgets** (`PROPGADGET` with `PropInfo`, automatic
  knob or image, `ModifyProp`/`NewModifyProp`).
* **Workbench and icons**: `ami68x -w programma [file...]` starts the program
  as if its icon had been double-clicked (no CLI, a `WBStartup` message on the
  process port with one `WBArg` for the program and one for each file,
  stack taken from the icon). icon.library reads and writes real `.info` files
  (images, default tool, tooltypes, drawer data): `GetDiskObject`,
  `GetDiskObjectNew` (default icon of the right type if missing),
  `PutDiskObject`, `DeleteDiskObject`, `GetDefDiskObject`, `FindToolType`,
  `MatchToolValue`. `tools/gen_icon.py` creates `.info` files for testing
  (in colour too, with `--glow` or `--newicon`).
* **ASL requesters** (`AllocAslRequest`, `AslRequest`, `FreeAslRequest` and
  the old `AllocFileRequest`/`RequestFile`): they are real Intuition windows
  built with GadTools gadgets, and resizable.
  * *File*: list with drawers first and sizes, entering drawers with
    one click, Parent, Volumes (volumes and assigns), Pattern/Drawer/File fields,
    double click or Return to confirm. Handles `DoPatterns`,
    `DoMultiSelect` (Shift+click, result in `fr_ArgList` with one lock per
    file), `DoSaveMode`, `DrawersOnly`, `RejectIcons`, `AcceptPattern`/
    `RejectPattern`, `FilterDrawers` and the initial values; drawer and file
    are remembered from one call to the next.
  * *Font*: list of fonts (topaz plus those in `FONTS:` if it is assigned) and
    of sizes, size field, preview; style, draw mode and
    text/background pens if requested.
  * *Screen mode*: PAL/NTSC LowRes/HighRes/SuperHighRes modes (interlaced
    ones too), width, height, depth, overscan and AutoScroll.
* **Intuition**: boolean gadgets (TOGGLESELECT too) and string gadgets
  (`STRGADGET` with editing), `IntuiText`, `Border`, planar `Image`s,
  `EasyRequest`/`AutoRequest` as native message boxes, `DrawInfo`, the Workbench
  public screen.
* **Fonts**: graphics.library draws with the RastPort's `TextFont`,
  whatever it is: fixed-width and proportional fonts (`tf_CharLoc`,
  `tf_CharSpace`, `tf_CharKern`), algorithmic styles (bold, italic,
  underlined), JAM1/JAM2/COMPLEMENT/INVERSVID; `TextLength`,
  `TextExtent`, `TextFit`, `OpenFont`, `AddFont`/`RemFont` and `AskFont`
  work on the real metrics. diskfont.library loads Amiga bitmap fonts
  from `FONTS:` (`.font` files with the sizes and one hunk file per size,
  the nearest one if the requested size is not there) and provides `AvailFonts`. The default
  font is an 8×8 one with the same metrics as Topaz 8 (the "Clean" font by
  Dale Schumacher, free licence; Topaz lives in the Kickstart ROM and is not
  used), with the Latin-1 accented letters. `tools/gen_amigafont.py`
  converts X11 bitmap fonts into Amiga fonts, proportional versions
  included, so all of this can be tested without protected fonts.

Options: `-z N` chooses the scale (host pixels per Amiga pixel, default 2).
For tests without a display: `SDL_VIDEODRIVER=dummy`, `AMI68X_EVENTS` (scripted
events, e.g. `"300:click:40:30;600:key:a;900:close"`), `AMI68X_SNAPDIR`
(saves the windows as BMP; also with the `snap:nome` event; `sclick` is a
Shift-click; `lost` is the left button's release gone to another program's
window), `AMI68X_REQUEST` (automatic answer to requesters).
`tests/run_gui.sh` builds and tests the example programs.

If no window can be opened (ami68x built without SDL2), the
ASL requesters take their answer from `AMI68X_ASL_FILE` (e.g.
`"Work:testi/lettera.txt"`), `AMI68X_ASL_FONT` (`"topaz.font/8"`) and
`AMI68X_ASL_MODE` (hexadecimal ID, e.g. `00029004`); without the variable they count
as Cancel.

Without SDL2 at build time ami68x still works: command-line
programs run and `OpenWindow()` fails cleanly.

## Real programs from Aminet

Besides LhA and vbcc, these original binaries run unmodified:

* **Play16 1.9** (`mus/play/Play16_v1.9`), a player for WAV, 8SVX, AIFF... with
  AHI output: it uses AHI's low-level API with four dynamic buffers,
  the sound hook that wakes up the task, and `asyncio.library` (loaded from
  `LIBS:`), which reads files with DOS packets sent to the filesystem.
* **DTview 1.3** (`gfx/show/DTview1.3`): loads images with
  `NewDTObject`, opens a screen of the right depth (24-bit
  RTG too) and copies the bitmap into it.
* **ShowDT 2.4** (`gfx/show/ShowDT24`, version with requester): asks for the
  size with `DTM_FRAMEBOX`, opens a screen and a backdrop window with
  `WA_SuperBitMap` that shows the image's bitmap directly.

| Play16 with AHI (in green, the captured sound) | DTview and ShowDT: 256-colour ILBM and 24-bit PNG (same result with both) |
|---|---|
| ![play16](docs/play16.png) | ![dtview](docs/dtview.png) |

### MUI 3.8

The real `muimaster.library` 3.8 from Aminet (`util/libs/mui38usr`) runs
unmodified, with its external classes (`MUI:Libs/mui/*.mui`, `.mcc`).
All 18 demos in the archive that do not ask for missing parts of AmigaOS
open, draw and respond: MUI-Demo (with the Listviews window:
directories and volumes), ShowHide, Pages, Slidorama, Layout, Popup, Balancing,
Virtual, Menus, DragnDrop, Class1-3, EnvBrowser, Subtask, InputHandler,
AppWindow and BoopsiDoor (a `colorwheel.gadget` inside MUI: clicking the
wheel moves the hue and saturation indicators). WbMan exits because it
looks for `SYS:WBStartup`.

```sh
M=tests/aminet/mui38usr/MUI
ami68x -A MUI=$M -A LIBS=$M/Libs -A ENV=/tmp/env $M/Demos/MUI-Demo
```

![mui](docs/mui.png)

MUI needed: `keymap.library` (with a real USA KeyMap struct),
`commodities.library` (objects without hotkeys; Exchange lists and commands the commodities), libraries from `LIBS:` in a
subfolder (`mui/Gauge.mui`), the display mode database
(`GetDisplayInfoData`, `FindDisplayInfo`, `NextDisplayInfo`,
`BestModeIDA`), `WhichLayer`, the first `IDCMP_REFRESHWINDOW` after
opening, the `WA_SizeBRight`/`WA_SizeBBottom` tags (with the sizing
gadget in the wrong border MUI found the inner area narrower
than expected and did not draw), the `StringExtend` of BOOPSI string
gadgets (MUI writes the colours there: without it, it wrote over ExecBase),
`BltMaskBitMapRastPort`, `AllocRemember`, the DosList (`LockDosList`,
`NextDosEntry`, `FindDosEntry`) and workbench.library's AppWindows. The
jump tables of commodities, rexxsyslib, lowlevel and amigaguide come
from the NDK 3.2 `.sfd` files (`tools/gen_lvo.py` now reads those too).

### ReqTools

The real `reqtools.library` 2.x from Aminet (`util/libs/ReqToolsUsr`) and its
demo run unmodified: message requesters with the patterned background,
string, number, file (including multi-select and drawer requesters), font,
palette (with the colour wheel, if you choose it in its preferences
editor, which runs too), volume and screen mode requesters.

```sh
R=tests/aminet/reqtools/ReqTools
cd $R/Demo && ami68x -A LIBS=$R/libs ./demo
```

![reqtools](docs/reqtools.png)

reqtools needed: `VideoControl` with the ViewPortExtra (it takes the
visible area from there, and therefore the size of the requesters), pattern
fill in `RectFill` (`SetAfPt`) and in `fillrectclass` (`IA_APattern`,
`IA_Mode`), the `NextImage` chain followed even after BOOPSI images,
Intuition's drawing order (GadTools gadgets, marked
`GTYP_GADTOOLS`, after the others and from last to first: that way the background,
created last, ends up under the buttons), bold text that does not widen
the character advance, `ParsePattern` copying patterns without wildcards
verbatim (an empty pattern means "no filter"),
`ViewPort.RasInfo` (from which the palette requester reads the depth),
`InitRequester` and binary environment variables (`GetVar` with
`GVF_BINARY_VAR`: ReqTools' preferences).

### colorwheel.gadget and gradientslider.gadget

The two AmigaOS 3.x BOOPSI classes used by the palette editors are
native: public under their own names and openable as libraries
(`gadgets/colorwheel.gadget`, with `cl_Class` in the ClassLibrary and
`ConvertHSBToRGB`/`ConvertRGBToHSB`). The wheel is drawn in RGB (with
ordered dithering on screens with few colours), follows the mouse,
notifies `WHEEL_Hue`, `WHEEL_Saturation` and the three RGB channels, and takes its
brightness from the gradientslider linked with `WHEEL_GradientSlider`; the
slider blends between the pens of `GRAD_PenArray`, horizontally or vertically.
`AMI68X_WATCH=indirizzo` reports the block that changes a long in memory:
that is how the write over ExecBase was found.

Getting Play16, DTview and ShowDT to work needed: DOS packets, `QueryOverscan`,
`SA_BitMap` screens, `WA_SuperBitMap` windows, `DTM_FRAMEBOX`, a
palette for truecolor images (as in V42 mode), AHI's string
tags (`AHI_TagBaseR`) and the Zorro II space ($200000-$9FFFFF) readable as
zeroed memory. On exit, SAS/C code reads back a list that lives on
a stack that has already been overwritten: on a real Amiga, without an MMU, that read
goes through harmlessly, and now it does here too.

### Personal Paint 7.1

Cloanto's Personal Paint 7.1c (which Cloanto allows for private, non-commercial
use, but not redistribution: it is not in the repository) runs
unmodified: you can draw freehand, with lines, circles and rectangles in the
palette colours, the menus open by moving the pointer to the top line
of the screen and pressing the right button, as on a real Amiga, and
the save requester writes a correct IFF ILBM (ByteRun1, 640×512 in
8 colours, read and redrawn identically outside ami68x). It also loads
images, reopening the screen in the right format (`Clown.pic`, 320×200 in
256 colours). Getting there needed:

* ExecBase's `MemList`, with one `MemHeader` for chip memory and
  one for fast memory, and `mh_Free` always up to date: Personal Paint reads it
  to decide how much memory to use (without it, it opened in "Memory save mode");
* exec resources (`AddResource`, `OpenResource`, `RemResource`) and a
  `draco.resource`: the DraCo is the Amiga compatible without custom chips, like
  ami68x, and the Personal Paint blitting libraries that find it do
  everything with the CPU and graphics.library instead of programming the blitter at
  `$DFF000`;
* layers created by the program on an arbitrary BitMap
  (`CreateUpfrontLayer`, `CreateBehindLayer`, the hook versions,
  `DeleteLayer`, `MoveLayer`, `SizeLayer`, `UpfrontLayer`...), which Personal
  Paint uses to draw into the image; `BltTemplate`, `ExtendFont` and
  `StripFont`, `GetPrefs` and `SetMouseQueue`;
* `BltBitMap` into and out of a screen's BitMap sees the screen
  as it is shown: what the program copies into the BitMap also ends up
  in the windows that cover it, and what it reads from it comes from the windows
  (Personal Paint copies the image there and computes list highlighting
  that way), while the screen layer under the windows stays as it was;
* keys go to the active window, not to the one under the pointer, on
  programs' screens too; and `DrawEllipse` with zero radius draws a
  dot instead of never finishing.

The `pittura` test (vbcc, in `tests/run_gui.sh`) checks all of these things
with a program written for the purpose.

To investigate programs that hang: `-t` traces system
calls; with `AMI68X_PCTRACE=1` the Guru Meditation lists the last 64
blocks executed (all of them with `-i`) and the code around the crash point;
`AMI68X_DUMP=indirizzo,lunghezza` (hexadecimal) adds a memory
region; `AMI68X_STRICTMEM=1` leaves the Zorro II space unmapped.

## AmigaDOS handlers loaded from disk

Host files and directories are served by ami68x itself, but a device can have
its own real Amiga handler, as on AmigaOS:

```sh
ami68x -M NOP=Devs/DOSDrivers/NOP program             # a DOSDrivers entry
ami68x -M MEM=Devs/MountList program                  # the MEM: entry of a MountList
ami68x -M MEMO=L/memoria program                      # the handler itself
```

or from the shell (`SystemTags("Mount MEM2: FROM DEVS:DOSDrivers/MEM2")`) or
with `MakeDosEntry`/`AddDosEntry`. The device enters the DosList with its
DeviceNode; on first access the handler (`Handler =`, also looked for next to the
mount file) is loaded with `LoadSeg`, started as a process with the
stack and priority from the mount entry and receives the startup packet (name,
`dn_Startup`, DeviceNode), as AmigaDOS does for handlers written in C
(`GlobVec = -1`). From then on `Open`, `Read`, `Write`, `Seek`, `Lock`,
`Examine`/`ExNext`/`ExAll`, `CreateDir`, `DeleteFile`, `Rename`, `Info`,
`NameFromLock`, `SetProtection`, `SetComment`, `OpenFromLock`... on names
on that device, on the volumes the handler adds to the DosList and on the files and
locks it has handed out become packets sent to its port: the caller
waits for the reply while the other tasks (the handler included) run.
Paths relative to a current directory on it also work, as do
assigns to its locks, `DoPkt`/`DeviceProc`/`GetDeviceProc`, and
`FileInfoBlock` names converted from BSTR to C strings as dos.library does.

Tested with `tests/vbcc/memoria.c` (a RAM disk written in C for the
test, with files, folders and its own volume) and with two real handlers from Aminet:
**NOP-Handler** (`util/misc/NOP-Handler`, streams of on-demand length) and
**Random-Handler** (`util/cli/random-handler`, thirteen random number
generators; it opens `input.device`, which now exists). Amiga
filesystems loaded from a mount entry (`FileSystem =` with `Device =`) and BCPL
handlers are not supported: disk images are read by ami68x's own filesystem (below).

## Floppy and hard disk images (ADF/HDF)

An `.adf` or `.hdf` file given to `-M` becomes an Amiga disk:

```sh
ami68x -M DF0=disk.adf DF0:c/program               # a program taken from the floppy
ami68x -M DF0=games.adf -M DH0=work.hdf program
tools/mkadf.py disk.adf -n Test --ofs src=Sources readme   # create an image
```

The filesystem is written from scratch in `src/adffs.inc` and runs as the device's
handler: a process that receives DOS packets like a real handler, so
everything that applies to handlers (above) applies here too, and the volume
(`Prova:`, the disk's name) appears in the DosList. It reads and writes
**OFS and FFS**, with or without international names (`DOS\0`..`DOS\3`); DirCache
disks (`DOS\4`, `DOS\5`) read-only. An image of up to 64 MB is
loaded entirely into memory when opened, so opening drawers and reading icons
does not wait for the host's disk (nor for the antivirus, on Windows); writes
go both to the in-memory copy and straight to the image file, with checksums, extension blocks, sorted hash chains
and bitmaps kept up to date: images stay intact for `xdftool fsck` and for
WinUAE. A disk with an invalid bitmap is revalidated at startup.
HDFs can be bare partitions (including with the cylinder geometry of
WinUAE/xdftool) or disks with an **RDB**: the partition with the device's name
is mounted, otherwise the first one.

Programs can also be started from the disk: `ami68x -M DF0=x.adf DF0:c/prog`
loads `prog` from the image, with `PROGDIR:` on the disk; `LoadSeg`, shell
commands (also from `C:` assigned to the disk), `OpenLibrary`/`OpenDevice`
from `LIBS:`/`DEVS:`, fonts, icons (`GetDiskObject`/`PutDiskObject`),
datatypes and the ASL requester read files through the handler.

When started from a disk this way, ami68x also puts into the drives the other images it
finds in the current folder (which is `Work:`), like inserted floppies:
ADFs in `DF0:`..`DF9:` (the first free one), HDFs in `DH0:`..`DH9:`, in alphabetical
order. Left out are images already mounted with `-M`, those that are not
AmigaDOS disks (games with their own format) and a second disk with the
same name as one already in a drive; `-n` mounts none of them. Their handler
starts the first time a program looks at the volumes (`LockDosList`), so
the Workbench finds them as inserted disks and shows their icons. `ErrorReport`
("insert volume...") answers Cancel: no disk is going to arrive.

Tested with `tests/vbcc/disco.c` (long files written in pieces, `SetFileSize`,
folders, renaming, protection bits, comments, a hundred files in the same folder,
full disk with `ERROR_DISK_FULL`) on OFS and FFS, and with `tests/vbcc/sudisco.c`
started from the floppy; the images used after the tests pass `xdftool fsck`.
The AmigaOS 3.1 commands taken from a real Workbench floppy run
this way: `Dir` (`ALL` too), `List`, `Copy ... ALL`, `Delete ... ALL`,
`MakeDir`, `Rename`, `Protect`, `Filenote`, `Search` (`PATTERN` too),
`Sort`, `Join`, `Type`, `Info`, `Avail`, `Version`, `Which`, `Eval`, `Date`,
`Assign`. For them `MatchFirst`/`MatchNext` enter folders
(`APF_DODIR`/`APF_DIDDIR`), `MatchPattern` accepts the precompiled patterns
(`P_ANY`...) that Search builds by hand, and there is the resident list
(`AddSegment`/`FindSegment`/`RemSegment` and the internal `Resident` command).
With `-A C=DF0:C` an assign can point to a folder on a mounted disk.

### The real Workbench

AmigaOS 3.1's `workbench.library` lives in ROM, but Cloanto, which holds the
rights to it, offers version 40.5 free of charge to keep on disk
([amigaforever.com/classic/download](https://www.amigaforever.com/classic/download/)).
A copy is in `libs/` (see `libs/LEGGIMI.txt`: the rights remain with Cloanto),
and `tools/get-wblib.sh` downloads it again from their site into `~/.ami68x/libs`. With
`-L workbench.library` ami68x uses the one on disk instead of its own, and `LoadWB`
from the Workbench floppy opens the real Workbench:

```
$ ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB
```

Every Workbench window is a native window: the backdrop window with the
volume icons (SYS: with a hard disk, RAM: with a memory chip, the
floppy with its own `Disk.info`), the drawers with the floppy's real icons
("Workbench3.1 97% full"), and the programs started by double-clicking (Clock,
MultiView). To make it run there is `InitResident` filling in the node from the
RomTag, `TaggedOpenLibrary`, icon.library's private functions (`GetIcon`,
`PutIcon`, the FreeLists), lock and directory packets to the host volumes'
port, `Flood` in graphics, and the Workbench process stays alive after
`LoadWB` has exited. SYS: and RAM: without a `Disk.info` get an icon generated by
ami68x (in `~/.ami68x/icons`, replaceable).

When booting from a floppy, SYS:, C:, S:, L:, DEVS: and FONTS: point to the floppy
(unless given with `-A`) and the current folder becomes the `Work:` volume. From the
Workbench, the following work:

* **icons can be dragged**: graphics' GELs (`InitGels`, `AddBob`,
  `SortGList`, `DrawGList`, `RemIBob`...) show the icon's Bob in a
  transparent window that follows the mouse, and the Workbench moves or
  copies it to where you drop it. While the button is held down the mouse stays with the
  window that received the press, as on an Amiga: dragging
  follows the pointer even outside the Amiga windows and the release always
  arrives;
* **colour icons**: GlowIcons (the icon format of AmigaOS 3.5 and
  3.2, with up to 256 colours of their own) and NewIcons are shown in their true
  colours, with transparency, even while being dragged; the selected icon is the
  second image or, if missing, the first one darkened. Neither Picasso96 nor
  a screen with more colours is needed: ami68x draws the colour image directly
  into the host window, and programs are left with an 8-colour image using the
  nearest pens. `PutDiskObject` (Snapshot, Information) preserves the
  colour part. Workbench 3.1 still draws the frame around icons;
  AmigaOS 4 and AROS PNG icons are not read yet;
* **IPrefs and backdrops**: when `LoadWB` is launched from a disk, ami68x first starts
  `C:IPrefs` from the same disk, as the Startup-Sequence does (`-p`
  skips it). IPrefs stays active as its own process and reads the preferences from
  `ENV:Sys` (in `~/.ami68x/env/sys`), following them with `StartNotify`: a
  file saved by a preferences editor reaches IPrefs immediately, via
  signal or message. With a `wbpattern.prefs` the Workbench windows
  and drawers get a backdrop: a 16x16 pattern or an image
  loaded with datatypes (IFF, GIF, PNG, BMP...). The Workbench draws it
  with a backfill hook (`WA_BackFill`), which ami68x calls on opening,
  on resizing and from `EraseRect`, giving the hook a BitMap that points
  to the host window; a 24-bit image stays true colour even on an
  8-colour screen, and the icons sit on top of it with the right background.
  An image for the main window 640 pixels wide or more is a
  wallpaper, not a tile: instead of repeating it as
  workbench.library 3.1 would, ami68x scales it to fill the window (aspect ratio
  kept, the excess cropped at the sides) and rescales it when the window changes
  size; drawers keep their tiles. There are also `LockPubScreenList` and `UnlockPubScreenList`. The file is written
  with WBPattern from the Extras floppy (mounted as DF1:, or placed in the
  Work: folder like the other ADFs): it opens from the Workbench, the presets and
  the editor work, and with Save or Use the open windows change backdrop
  immediately. There is no screen backdrop (outside the windows), because on
  ami68x the screen is the host's desktop. Programs that detach
  from the shell like IPrefs (`cback` startup) find their own seglist in
  `cli_Module` and stay loaded;
* **palette** (`palette.prefs`): IPrefs passes colours and pens to Intuition with
  the private function `SetIPrefs`, and ami68x recolours the Workbench screen
  immediately; the Workbench "reset" that IPrefs asks for (`CloseWorkBench` and
  `OpenWorkBench`) always succeeds without closing the windows, because the colours
  are already in place. This way the MagicWB palette and the backdrop coexist;
* **colours and pens**: the Workbench has 8 colours, or as many as chosen in
  Prefs ▸ ScreenMode (up to 256, applied immediately). Pens beyond the
  8 system ones are free: `ObtainBestPen` gives one with the exact colour
  when none of those in use is good enough (according to `OBP_Precision`),
  `ObtainPen` takes one (exclusive too) and `ReleasePen` gives it back,
  as in graphics.library. With MagicWB and 256 colours the images of
  Directory Opus and MUI have their own colours instead of the nearest of the 8;
* **quitting**: the Workbench ▸ Fine... (Quit...) menu or the close gadget of the
  Workbench window ask whether to close everything, and with "Esci" (Exit) ami68x
  terminates together with the open programs. The question is in Italian
  or English depending on the system language (`AMI68X_LANG=it` or `en`
  chooses);
* **zoom gadget**: windows with both the sizing gadget and the
  depth gadget also have the zoom gadget (as on AmigaOS), which toggles between
  the current size and the one given by `WA_Zoom` or the minimum;
  `ZipWindow` does the same;
* **Shell** from the System drawer: the shell has built-in `CD`, `Echo`, `Prompt`,
  `EndCLI`/`EndShell`, `Why`, `NewShell`/`NewCLI`, and the other
  commands come from the floppy's C:;
* **MultiView** opens its requesters and shows images with datatypes
  (on DBLPAL and similar screens too) and text files with `ascii.datatype`
  (a subclass of `text.datatype`, scrolling by lines and columns;
  a UTF-8 file from the host is shown in Latin-1, the Amiga's character set) and
  **AmigaGuide** documents (`.guide`) as `amigaguide.datatype` shows them:
  nodes (`@node`), attributes (`@{b}`, `@{i}`, `@{u}`, `@{fg shine}`,
  `@{bg fill}`, `@{plain}`...), links as buttons (`@{" Introduzione "
  link intro}`, also to another file: `altro.guide/main`), `@wordwrap`/`@smartwrap`
  text wrapped at the window's width, and at the top the
  row of Contents, Index, Help, Retrace, Browse < and Browse > buttons;
* **reliable double click**: `IntuiMessage`s carry the time at which the
  button was actually pressed, not the time at which the program reads them,
  so a double click stays a double click even if the Workbench was busy between the
  two clicks; the double-click time is the host system's (at least half a
  second). An icon's Bob appears only when the icon moves, and its
  window lets clicks through. The click that activates a window also counts
  as a click (on Windows SDL discarded it, and a double click on an icon
  in an inactive window became a single click), and the button
  release goes back to the window that received the press even if another
  one has meanwhile opened under the pointer;
* **main window with sliders**: if `ENVARC:Sys/wbconfig.prefs`
  is missing, ami68x writes one in which the Workbench window is a
  normal window (500×220, with sliders at the bottom and on the right) instead of
  a backdrop as large as the desktop. Workbench ▸ Backdrop followed by
  Window ▸ Snapshot ▸ Window turn it back into a backdrop;
* scrolling and resizing of windows: Intuition keeps the layer's
  `DamageList` (with `LAYERREFRESH`), `BeginRefresh`/`BeginUpdate`
  restrict drawing to the area to be refreshed and `EndUpdate(..., TRUE)`
  clears it, so the Workbench redraws the icons uncovered by enlarging a window;
* **Ed** from the floppy: reads done with `PutMsg` to the console wait for the
  key without stopping the program, and `ACTION_DISK_INFO` gives Ed its
  window for the menus.

`libs/` also contains IconLib's `icon.library` 46.4 (freeware by Peter
Keunecke, Aminet `util/libs/IconLib_46.4.lha`, see `libs/LEGGIMI.txt`):
`-L icon.library` uses it instead of ami68x's. It is experimental: classic
icons work, but some GlowIcons on an 8-colour screen come out
empty. ami68x's own `icon.library`, used by default, shows GlowIcons in
colour, on that screen too.

#### Icon themes: NewIcons and GlowIcons from Aminet

With `-I` the Workbench (and every program that uses icon.library) shows the
icons from a set instead of those on the disks. The set can be a
folder of `.info` files or directly the LhA archive as downloaded from
Aminet, without extracting it: ami68x reads LhA archives by itself (methods
`-lh0-`, `-lh5-`, `-lh6-`, `-lh7-`, level 0, 1 and 2 headers, CRC
checked). For example:

* **NewIcons 4.6** (Aminet `util/wb/NewIcons46.lha`, freeware, freely
  distributable as an intact archive): icons for the whole Workbench
  (drawers, preferences editors, Shell, Clock, the `def_` icons for disks,
  RAM, drawers, tools and projects);
* **StandardGlowIcons** (Aminet `pix/gicon/StandardGlowIcons.lha`): a
  collection of thousands of GlowIcons by various authors, sorted by category.

```
$ ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf -M DF1=extras.adf \
         -I StandardGlowIcons.lha -I NewIcons46.lha DF0:C/LoadWB
C:\Amiga> ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf -I NewIcons46.lha DF0:C/LoadWB
```

Several sets can be given: the first one is searched first, then the others. The
`AMI68X_ICONS` variable does the same (sets separated by `;`), so the theme
applies to every launch. The zips for Windows and macOS include, next to ami68x,
`NewIcons46.lha`, the Aminet archive as it is (its licence
allows distribution as an intact archive; `tools/fetch-newicons.sh`
downloads it and checks its SHA-256 during the build). The other sets are not
included: they are downloaded from Aminet, each with its own licence. For
GlowIcons the settings window does it, if you choose it and it is missing.

The archive can also be inside a disk mounted with `-M`: `-I
DH0:Icone/NewIcons46.lha`, or just the name, which, if it is not on the PC, is
looked for in the `Icone` (or `Icons`) folder of the mounted disks. ami68x
reads it directly from the image, before the system starts. The HDF made
by `tools/crea-hdf-wb31.py` already has the two archives downloaded from
Aminet in `DH0:Icone`, so all you need is:

```
ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:
ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:
```

How the icon is chosen: an icon read from disk takes the image of the set's
icon with the same name (Prefs, Font, Shell, Clock...); if there is more
than one, the one whose folders most resemble the icon's path
(`Prefs/Font` prefers `Prefs/Font.info` or `Preferences/1/Font.info` to just any
`Font.info`), and a drawer or a disk only takes the icon of a
drawer or a disk, a tool or a project only that of a
tool or a project. Volume icons use `def_RAMdisk`/`RAM`
for RAM:, `HD`/`Harddisk` for host volumes, `def_disk` for
floppies; printers, keymaps and monitors in `Devs` also use
`Printer`/`Keymap`/`Monitor`. The icons made up for files without a `.info`
(`GetDiskObjectNew`, `GetDefDiskObject`) are the set's `def_disk`, `def_drawer`,
`def_tool`, `def_project`, `def_trashcan`. An icon that the set does not
have stays as it is.

The icon keeps everything else of its own (type, default tool, tool types, drawer
window). Since the set's images are usually larger, the
positions saved for the original icons are scaled up proportionally
(the drawer's rows and columns stay rows and columns), and so is the drawer window;
what `PutDiskObject` writes back (Snapshot, Information) is the original
icon, with its own image and its own position if it has not been moved:
the theme never gets into the disks. `-v` shows which file of the set was chosen
for each icon.

Limitations: no `DOS\6`/`DOS\7` (long names), no floppy change
once a program is running, the mini-shell's built-in `Delete` works only
on the host.

### Booting a whole disk: Startup-Sequence and installing to an HDF

Given just the device name, ami68x boots the disk like an Amiga: it runs
`S:Startup-Sequence` (and therefore `S:User-Startup`, IPrefs, `LoadWB`...):

```sh
tools/mkadf.py wb31.hdf -n Workbench --size 134217728   # an empty 128 MB HDF (FFS)
ami68x -n -w -M DF0=install.adf -M DF1=workbench.adf -M DF2=locale.adf \
       -M DF3=extras.adf -M DF4=fonts.adf -M DF5=storage.adf -M DH0=wb31.hdf \
       DF0:Installer DF0:Install/Italiano               # the Installer, as from the Workbench
ami68x -M DH0=wb31.hdf DH0:                              # poi: avvio dall'HDF
```

This way you can install AmigaOS 3.1 with the **real Installer** from your own
floppies onto an HDF and then use it as a system disk. When booting from a disk,
`SYS:`, `C:`, `S:`, `L:`, `DEVS:`, `FONTS:`, `LIBS:` and `ENVARC:`
(`Prefs/Env-Archive`) point to the disk, `RAM:` starts empty, and if
`workbench.library` and `locale.library` are in `LIBS:` those are used (with the
disk's `locale.library` and `ENVARC:Sys/locale.prefs` the Workbench speaks
Italian, with local dates and numbers).

All of this, and the rest, is done on its own by `tools/crea-hdf-wb31.py` (Python 3
and ami68x, nothing else): from your own Workbench 3.1 ADFs (Install, Workbench,
Locale, Extras, Fonts, Storage; recognised by volume name) it makes a
ready-to-use HDF:

```sh
tools/crea-hdf-wb31.py --adf folder-with-the-adfs --out wb31.hdf
ami68x -M DH0=wb31.hdf DH0:                             # or with -I NewIcons46.lha
ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:    # GlowIcons from DH0:Icone
```

1. an empty 128 MB HDF with `tools/mkadf.py`;
2. the original Italian Installer, whose buttons ami68x presses by itself
   (`--interattivo`: you press them; `--lento 3` on a slow computer);
3. from Aminet: Directory Opus 5, NoWinED, MUI 3.8, SnoopDos, ToolManager 2.1,
   MagicMenu, MultiCX, iTidy, Annotate and LhA, extracted by ami68x itself
   (`ami68x -X archivio.lha cartella`, also a self-extracting `.run` such as
   `lha.run`) and copied onto the HDF with the Workbench's `Copy`;
4. Workbench in Italian (`locale.prefs`) with 256 colours (`screenmode.prefs`)
   with the first 8 from MagicWB (`palette.prefs`; `--senza-magicwb` keeps the 4
   greys of 3.1, and the MagicWB
   icons of MUI and the other programs only have the right colours with
   that palette), ami68x's image as the backdrop
   (`dist/logo/ami68x-sfondo.png`, `ami68x-sfondo.png` in the zips; `--sfondo`
   for your own image, `--senza-sfondo` for the generated marble), icons arranged in the drawers, `S:User-Startup` for
   MUI and DOpus, and ToolManager with a bar of program icons
   (in colour with a `-I` theme) and the same entries in the "Strumenti" (Tools) menu;
5. in `DH0:Icone`, the NewIcons 4.6 and StandardGlowIcons archives downloaded
   from Aminet, intact, for `-I` (`--senza-icone` to leave them out).

The Preferences work from the HDF, including `ScreenMode` (PAL and RTG modes,
with frequencies computed from graphics.library's `MonitorSpec`s).

**The Workbench's resolution.** On ami68x the Workbench is the PC's
desktop, so the resolution chosen in ScreenMode says how big an Amiga pixel
is on the monitor, as changing the resolution does on an Amiga: the
biggest pixels with which the columns and the lines chosen all fit the
desktop. On a 1920 x 1080 desktop: PAL HighRes (640x256) gives pixels 3 times
bigger, 640x480 2.25, HighRes Laced (640x512) 2, as with no preference,
800x600 1.8, SuperHighRes 1.5, 1024x768 1.4; never fewer than 640 columns, nor
pixels smaller than the PC's. Where the scale is not whole, only the edge
between two Amiga pixels is blended, in proportion: text stays sharp and even.
**Use** and **Save** apply it at once, with no restart: the open windows
change size on the monitor, those that filled the screen fill it again and
none is left outside. **Save** also finds it at the next start. On Windows the
Workbench uses the monitor's real pixels even with the display scale at 125%
or 150%. The number of colours applies at once.

AmigaOS remains Cloanto's: the script contains nothing of theirs and the resulting
HDF is for personal use.

Scripts run with a native interpreter: `If`/`Else`/`EndIf` (`EXISTS`,
`WARN`, `ERROR`, `FAIL`, `NOT`, `EQ`/`GT`/`GE`, `VAL`), `Skip`/`Lab`,
`Quit`, `FailAt`, local and global variables (`Set`, `SetEnv`, `Get`,
`GetEnv`, `UnSet`, `$var`), `Path ... ADD`, `Execute` with `.KEY`, `.BRA`,
`.KET`, `.DOLLAR`, `.DEF` and `<nome$predefinito>`, and redirections written
before the command (`Run >NIL: prog`). `SetPatch` and the
`DEVS:Monitors` drivers are skipped (they are not needed). Multiple assigns are also
supported (`Assign ADD`, `Assign DEFER`/`PATH`): `Open`, `Lock` and `LoadSeg`
search all the folders of an assign, as MUI does with
`Assign ADD LIBS: MUI:Libs`. Handlers in `L:` (such as `Queue-Handler`) are
loaded from disk.

The Installer needed hand-built custom gadgets (with their
hook in `MutualExclude`) and an `ObtainGIRPort` that gives a copy of the
RastPort; the rest of AmigaOS needed: `AddBuffers`, `StrToDate`, utility's named
objects (`AddDataTypes`), `Pack`/`UnpackStructureTags`,
`Allocate`/`Deallocate`, `ReadPixelLine8`, `WriteChunkyPixels`,
`Get`/`SetRPAttrsA`, `ScalerDiv` and `expansion.library` with BootNodes.

Tested on the HDF installed this way: Directory Opus 5.107 (listers, button
bank, dates in Italian), ToolManager 2.1 in `WBStartup` (dock with
buttons, entries in the Workbench's Strumenti menu, AppIcons, programs started
as from the Workbench or from the CLI), MUI 3.8, NoWinED, the MagicMenu
3.1 preferences, SnoopDos, iTidy, Annotate. For ToolManager: GadTools' `CreateMenusA`
also accepts an array of items only (that is how the Workbench builds the
Strumenti menu), dos.library's `NewLoadSeg`, and a `CON:` console with the
`AUTO` option opens its window only on the first read or write.
ShowConfig, MEmacs, Ed and KeyShow from the 3.1 drawers also run. For
them: exceptions (line-A, line-F, illegal instruction, `TRAP #n`) go to the
task's `tc_TrapCode` with a 68030 frame instead of ending in a Guru
(that is how ShowConfig probes the MMU instructions); `$DFF004` and `$DFF07C` can be
read and report Alice and Lisa (AGA PAL chipset), and chip memory is at
`$1000-$1FFFFF`; `PubScreenStatus` and public screens with `SA_PubName`;
`BuildEasyRequestArgs`, `BuildSysRequest`, `SysReqHandler` and
`FreeSysRequest` (the requester is the host's message box and the
answer is already there, as MUI requires); `pr_ReturnAddr` points, as on an
Amiga, to the word holding the stack size (sp at startup + 4): startup codes
that find the stack from there on exit (KeyShow) return to the right place.
HippoPlayer does not: it plays by programming Paula and the CIAs directly. With a
`wbpattern.prefs` in `ENVARC:Sys` the Workbench window and the drawers
have their backdrop from startup, and a theme (`-I`) gives colour icons even to
drawers that have none in the set (using its `def_drawer`).

MetaComCo's ABasiC also runs (the 1985 BASIC on the "CLI1.0" disk,
Kickstart 1.0/1.1). For it: `LoadSeg` counts hunks at the CODE/DATA/BSS
blocks as AmigaOS does, not at `HUNK_END` (its linker writes one twice);
dos.library has Kickstart 1.x's entry at `-28`, used to call AmigaDOS's
BCPL routines (`D0` = the global): the ones ABasiC uses to start the
CON-handler on its own window (RAW if `dn_Startup` = -1) and to end it with
`ACTION_END` are there; `Open("*")` opens the console of `pr_ConsoleTask`,
and `GetConsoleTask`/`SetConsoleTask` read and change it. Test:
`tests/vbcc/bcplcon.s`.

### Custom chips and Deluxe Paint IV

Some system-friendly programs still touch the chips in a few places:
Deluxe Paint IV switches bitplane DMA on and off with `DMACON` and drives
the blitter itself, between `OwnBlitter()` and `DisownBlitter()`. ami68x now
serves them (`src/chip_custom.c`):

* the register page (`$DFF000`) stays unmapped; every access faults, and
  the x86 instruction that made it (a load or a store, from the JIT or the
  interpreter) is carried out on the registers and then skipped. It works on
  Linux, Windows and macOS (Rosetta 2 included);
* `DMACONR` can be read (with the blitter's `BZERO`; `BBUSY` is never set:
  a blit is over as soon as it starts), as can `INTENAR`, `INTREQR`,
  `ADKCONR`, the beam position (`VPOSR`/`VHPOSR` follow the host clock, a PAL
  frame of 313 lines every 20 ms), the Alice and Lisa IDs, released mouse
  buttons and an idle serial port; the other registers keep what is written
  to them;
* the blitter works at once, on memory, when `BLTSIZE` (or the ECS
  `BLTSIZH`) is written: four channels, shifts, masks, descending mode,
  inclusive and exclusive fill, lines;
* a screen here is a canvas of pixels: when a blit touches a screen's
  bitplanes, the words are read from and written to the pixels shown
  (windows included), and the planes in memory get the same word;
* graphics.library honours the `minterms` a program writes into the
  RastPort itself (`Draw`, `PolyDraw`, `RectFill`: that is how Deluxe Paint
  inverts a single bitplane for its cross-hair and the chosen tool), and a
  RastPort with no layer on a screen's BitMap draws on what the screen shows,
  as on an Amiga, where they are the same memory;
* Intuition requesters (`struct Requester`, with `Request` and
  `EndRequest`): that is how Deluxe Paint builds its dialogs ("Choose
  Screen Format", "Load Picture"). A requester has its own layer and
  RastPort (`ReqLayer`) and its own gadgets (also added with `AddGList`
  given the requester); it blocks the window's gadgets while it is up and
  sends `IDCMP_REQSET` and `IDCMP_REQCLEAR`; an `ENDGADGET` gadget ends it;
* `DOSBase->dl_Root` with a `RootNode` and a `DosInfo`: programs written for
  1.3 walk `di_DevInfo` themselves to list disks and assigns, without
  `LockDosList` (the "Disks" button of Deluxe Paint's requester);
* a View of the program's own (`InitView`, `MakeVPort`, `MrgCop`,
  `LoadView`): that is how Deluxe Paint plays animations, with one copper
  list per BitMap swapped in `LOFCprList`. Each copper list remembers its
  ViewPort's BitMap, `LoadView` shows it on the screen in front and
  `LoadView(GfxBase->ActiView)` gives the screen back;
* printer.device prints to files, in the `AMI68X_PRINTDIR` folder (else the
  current one): text (`CMD_WRITE`, `PRD_RAWWRITE`, without the ESC commands)
  to `ami68x-print.txt`, a RastPort (`PRD_DUMPRPORT`, Deluxe Paint's
  "Print") to `ami68x-print-001.png`, `-002`...; its PrinterData tells a
  300 dpi colour printer, 8 by 11 inches;
* `SetPrefs` keeps the preferences `GetPrefs` then gives back (Deluxe Paint
  keeps its print settings there); a LONGINT gadget updates `si_LongInt`
  also when it is left with a click rather than Return;
* a screen with a `TopEdge` (Deluxe Paint's palette and "Ranges", short ones
  at the bottom of the display) opens its window over the screen opened
  last, as far down as its `TopEdge`;
* `BltBitMap` and `BltBitMapRastPort` from a BitMap whose `BytesPerRow` is zero
  repeat the same line over and over: that is how Deluxe Paint stretches the
  pictures of its buttons on screens denser than Lo-Res;
* Extra Halfbrite screens (64 colours: the second 32 are the first ones at half
  brightness) and HAM ones (6 and 8 planes) show their own colours (test
  `mezzetinte`).

Deluxe Paint IV is from 1991 and multiplies the free memory in 32 bits: with
more than about 32 MB the sum goes negative and it says "Not enough memory to
animate", as on an Amiga expanded that far. So `AvailMem` tells programs called
`DPaint...` or `DeluxePaint...` at most 30 MB (all the memory is still there,
`MEMF_TOTAL` tells the truth). For another program with the same defect, or for
another limit, there is the option `-a`:

```sh
ami68x -a 30 program
```

`AMI68X_CHIPLOG=1` prints every register access and every blit on stderr.
Deluxe Paint IV now draws: lines, rectangles, filled circles, flood fill,
airbrush, palette, brushes picked up from the screen and stamped; IFF
pictures and ANIM animations load and save from its requesters, it prints
(to files), writes with the fonts on disk, and plays animations of several
frames. The copper, sprites, Paula audio and chip interrupts are
still left out: games need them, these programs do not.

### CIAs, game ports and Workbench games

The small games that run in a Workbench window (MiniArcanoid, WBArmy,
WBsteroids from Aminet) read the mouse button and joystick fire on CIA-A
themselves, the joystick in `JOY1DAT`, and open lowlevel.library. Outside
WHDLoad mode ami68x now serves them (`src/chip_host.c`):

* the CIA pages (`$BFE001`, `$BFD000`) go through faults like the custom
  chip page. CIA-A `PRA` gives the left mouse button (bit 6) and port 1 fire
  (bit 7); the timers count at the E clock rate (709379 Hz) from the host
  clock, the TOD at 50 Hz on CIA-A and 15625 Hz on CIA-B; the other
  registers keep what is written to them;
* `JOY0DAT` follows the pointer, `JOY1DAT` the joystick or gamepad (and, in
  the ami68x window, the arrow keys with Ctrl or right Alt as fire),
  `POTGOR` the right and middle buttons;
* lowlevel.library is native (`src/lowlevel.c`): `ReadJoyPort` (mouse on
  port 0, joystick or gamepad with its buttons on port 1), `GetKey`,
  `QueryKeys`, `GetLanguageSelection`, `ElapsedTime`. The one on the
  Workbench 3.1 disk does not start, because it looks for keyboard.device.
  `AddKBInt`, `AddTimerInt` and `AddVBlankInt` return a handle but the
  function is not called;
* a program that puts its own vectors in the exception table (at `vec*4`,
  VBR 0; WBArmy does it for its `TRAP`s) gets them used for vectors 4 to 11
  and 32 to 47, before `tc_TrapCode`.

WBArmy uses its own font: install it with its `InstallFont`, or point to it
with `-A FONTS=<its fonts folder>`. Test: `tests/vbcc/hardware.s`.

## NetBSD/amiga (experimental)

ami68x can start a Unix system too: **NetBSD/amiga**, on the processor and the
machine it needs (Amiga 4000, 68030 with MMU, 68882, clock, serial port and IDE
disks). It is a mode of its own: it uses neither AmigaOS nor a Kickstart, and
the Workbench and the games are not touched by it.

It takes two files from
`https://cdn.netbsd.org/pub/NetBSD/NetBSD-11.1/amiga/`, which are not part of
ami68x: the kernel `binary/kernel/netbsd-INSTALL.gz` (as it is) and the
installation disk `installation/miniroot/miniroot.fs.gz` (to be unpacked). From
PowerShell or the Command Prompt:

```
ami68x --netbsd netbsd-INSTALL.gz miniroot.fs
```

The console is the window it is started from. The question about the keyboard is
answered with `6` (us: the real keyboard is the host's); at "(I)nstall or
(U)pgrade?" Ctrl+C leads to the command line. **Before leaving**, type `halt` and
wait for "The operating system has halted"; then Ctrl+] closes ami68x.

- Up to two disk images, with no headers; NetBSD writes to them: use a copy.
  With two disks the kernel starts from the **last** one: first the disk to be
  filled, then `miniroot.fs`.
- `-m <MB>` memory (64 when not given), `-s` single user, `-a` asks for the
  boot disk.
- `-g` the Amiga's screen in a window, with keyboard and mouse (below).

### The complete system and the X server

The simplest way is `ami68x-netbsd.zip`, among the files of
[release v0.2.37](https://github.com/secur-hub/ami68x/releases/tag/v0.2.37): the
kernel and a 2 GB disk with NetBSD 11.1 already installed, C compiler and X
included. Unzip it into ami68x's folder and, on Windows, open `NetBSD.cmd`. The
licences and the address of the sources are in the zip.

Otherwise, with the kernel `binary/kernel/netbsd-WSCONS.gz` and a disk NetBSD is
installed on:

```
ami68x --netbsd netbsd-WSCONS.gz netbsd.img -g -m 128
```

The screen is 640×400 in 256 colours. Log in as `root`; `startx` starts the X
server with the window manager `ctwm` and a terminal: the left button on the
background opens the menu. To finish, `shutdown -h now`, and close the window
when "The operating system has halted" appears.

- A click takes the mouse, F11 lets it go; F12 or Alt+Return, full screen.
- Leave the keyboard American inside NetBSD: ami68x translates the characters
  of the real one (`@ # [ ] { } | \` too). Accented letters cannot be typed.
- The window it is started from becomes the second port, `tty00`.
- The machine runs as fast as the PC allows, with the right clock. On a laptop
  with a Core i3-1005G1: about 40 seconds to `login:`, then one or two
  minutes for `startx` to show the windows. The first boot takes some minutes more,
  because NetBSD prepares its list of fonts.
- **Installation**: tried with all the sets of NetBSD 11.1, compiler and X
  included (about 820 MB on a 2 GB disk), unpacking them by hand from the
  miniroot's command line. The guided installation program has not been tried.
  The disk needs the Amiga's partition table (RDB).
- Tried: booting and halting, `cc`, X with a terminal, menus, keyboard and
  mouse, the internal network (`lo0`). There is no network to the outside, no
  sound and no floppy.

## Why not like WinUAE

| | WinUAE | ami68x |
|---|---|---|
| What it emulates | the whole Amiga: CPU, custom chips, Kickstart | the CPU only |
| Operating system | original Kickstart/Workbench, emulated | reimplemented natively |
| Files | virtual disk / mounted directory | host files, Amiga paths mapped |
| Window | emulated Amiga screen | native host windows (SDL), or the terminal for CLI programs |
| Games/demos that use the hardware | ✅ | ✅ the ones installed with WHDLoad (chips emulated just for them); ❌ the ones that boot from a floppy without WHDLoad (reported with a clear message) |
| "System-friendly" programs | ✅ | ✅ faster and integrated with the host |

## How it works

**Memory.** The 4 GB of the 68k address space are reserved as a single
host mapping: an Amiga address `a` lives at `g_mem + a`, so no
bounds checking is needed. The "chip RAM" (2 MB at `$0`) and the "fast RAM"
(at `$40000000`) are mapped. The ROM area is left unmapped: a
program that writes directly to the hardware is stopped with a message
explaining why, instead of behaving strangely. The custom chip page
(`$DFF000`) is unmapped too, but its accesses are carried out on the
registers (see "Custom chips and Deluxe Paint IV"), and so are the CIA ones (see
"CIAs, game ports and Workbench games"). The 68k is
big-endian: every access goes through a `bswap`.

**Translation.** Each instruction is decoded only once into an `insn_t`,
with the extension words already read and PC-relative addresses already resolved.
Instructions are then grouped into cached basic blocks
(`translate.c`). The x86-64 backend (`jit_x64.c`):

* emits common instructions inline (MOVE, MOVEM, ALU, LEA, Bcc/DBcc,
  BSR/JSR/RTS, shifts including those with the count in a register, MUL…), 97-98%
  of the code; the rest calls the interpreter's C handlers, so the semantics
  are always the same; the rare cases of an inline instruction (for example a
  shift by 0 or by more than 31 positions) jump to an out-of-line stub that
  calls the handler;
* performs a **condition code liveness analysis** that continues into the following
  blocks (decoding their first instructions): flags that nobody
  reads are not computed; the following code that was examined becomes a
  dependency of the block, so if it is modified the block is retranslated;
* keeps the most used 68k registers in **x86 registers** (four: `r10`, `r11`,
  `r14`, `r15`), **across blocks too**. Normal blocks all use
  the same global set, the four registers most used by the code
  translated so far (recomputed after 32, 64, 128... blocks;
  if it changes, translations start again from scratch at the first safe moment), and
  so along chained jumps the registers stay where they are, even
  through blocks that do not touch them. A loop closed within a block picks
  its own, putting the ones it shares with the global set in the same
  x86 registers. Each block has a register "map": a jump between two
  blocks with the same map goes straight past the target block's loads,
  otherwise it goes through a small **adapter** generated at
  link time, which moves only the registers that differ. The indirect
  jump cache (`RTS`, `JMP (An)`) also knows about the maps. Registers go back
  into the `cpu_t` only when exiting to the dispatcher or before calling
  a C handler;
* executes `cmp` + `bcc` with a single x86 `jcc` when the host flags are still valid;
* **chains blocks**: exits to known addresses become a single
  `jmp` to the next block, linked the first time; saving
  the PC for the dispatcher is done in a stub off the fast path;
* uses an **indirect target cache** for `RTS`/`JMP (An)`.

**Self-modifying code** (common on the Amiga). Each 256-byte chunk containing
translated code is marked in a bitmap. Every store checks it and, if the chunk is
marked, throws away exactly the overwritten blocks and unlinks the jumps
chained to them. Not even `CacheClearU()` is needed.

**System calls.** Each library has a real jump table
(`JMP abs.l` at −6, −12, …), so `SetFunction()` works too. The target
stub contains a line-A opcode (`$Axxx`, unused on the Amiga) that passes
control to the corresponding C function. Function names, offsets and registers
come from the official `.fd` files (`tools/gen_lvo.py`).

**Implemented natively:**

* `exec`: memory (AllocMem/Vec, pools), lists, signals, ports and messages,
  semaphores, `RawDoFmt`, `SetFunction`, `Supervisor`, I/O to devices;
* `dos`: Open/Read/Write/Seek with buffering, locks, Examine/ExNext/ExAll,
  complete `ReadArgs`, `VPrintf`/`VFPrintf`, `#?` patterns (MatchFirst…), variables,
  LoadSeg/RunCommand, dates; real AmigaDOS handlers for mounted devices;
* **child processes**: `SystemTagList()` and `Execute()` go through a mini-shell
  with `>`, `>>`, `<` redirections, the built-in `Delete` command and a command
  path (current directory, main program's directory, `-P dir`,
  `C:`). The child runs synchronously in the same emulator, with its own
  stack, its own arguments and its own `PROGDIR:`; an `Exit()` in it terminates only
  the child; when it ends its translated code is discarded;
* `utility`; the IEEE double and single precision and FFP math libraries, all on the host's
  `libm`; `timer.device`; 68881/68882 FPU.

**Paths.** Amiga names are mapped onto host directories through assigns,
case-insensitively as in Amiga filesystems:
`SYS:` is the current directory, then `RAM:`, `T:`, `ENV:`, `PROGDIR:`,
`HOST:` (the root `/`) and those added with `-A NOME=dir`.
On output, ISO-8859-1 characters and the Amiga console's CSI sequences (`$9B`)
are converted to UTF-8 and ANSI for the terminal.

## Usage

```sh
make                  # with SDL2 (libsdl2-dev) the windows work
./ami68x              # the settings window, or the Workbench at once
./ami68x --settings   # the settings window, always
./ami68x amiga_program [arguments...]

  -t           trace every library call (strace style)
  -v           translation/JIT statistics at exit
  -i           interpreter only (no JIT)
  -w           start as from Workbench: no CLI, a WBStartup message with the
               program and the files that follow as WBArgs (projects)
  -s           stop at the first unimplemented library function
  -m <MB>      fast RAM (default 64)
  -a <MB>      AvailMem tells at most this much free memory: for old
               programs that miscount with more (Deluxe Paint: 30 by itself)
  -S <KB>      stack (default 256)
  -A NAME=dir  add an assign (also to a mounted disk: -A C=DF0:C)
  -L name      use the library name from disk (LIBS:), not ami68x's own,
               e.g. -L workbench.library
  -P dir       add a directory to the command path (child processes)
  -M NAME=file mount a device served by an AmigaDOS handler: file is a
               DOSDrivers entry, a MountList, the handler itself or
               a disk image (ADF/HDF), e.g. -M DF0=disk.adf
  -n           started from a disk, do not mount the ADF/HDF files of the
               current folder (Work:) as further disks
  -p           LoadWB from a disk: do not start the disk's C:IPrefs first
  -I set       show the icons of a set: a folder of .info files or an LhA
               archive, e.g. NewIcons46.lha or StandardGlowIcons.lha from
               Aminet; repeated, the following sets are fallbacks (also
               AMI68X_ICONS, the sets separated by ';')
  -z N         window scale, 1.5 too (default 2)

./ami68x --whdload Game.slave|Game.info [WHDLoad options]   a WHDLoad game
./ami68x --whdinfo Game.slave                               what the Slave asks for
```

### On Windows

`ami68x.exe` is the same program built for 64-bit Windows (Intel/AMD):
a single file, with SDL2 inside: a double click opens the [settings
window](#with-a-double-click-the-settings-window) (or the Workbench at once).
It is a Windows program, with no console of its own: the double click, a
disk or a game opened from File Explorer and the games started from the
Workbench open no console window. From the Command Prompt or PowerShell you
use `ami68x` (in PowerShell `.\ami68x`), which is `ami68x.com`: a small
console program next to `ami68x.exe`, which starts it with the same
arguments, the same console and the same handles (a pipe or a file stays
one), waits for it and gives back its exit code. Typed with no extension,
Windows takes `.com` before `.exe`. Launched by its full name, `ami68x.exe`
still writes into the console it starts from (`AttachConsole`), but the
prompt does not wait for it. An Amiga CLI program opened from File Explorer
(*Open with ami68x*, *Send To*) gets a console of its own instead, to show
what it writes, kept open until a key. (v0.2.24 had `ami68xw.exe` for the
double click: the associations made with it go back to `ami68x.exe` by
themselves.) The JIT generates code for the Windows calling convention, Amiga
tasks run on fibers, and Amiga memory is reserved with `VirtualAlloc`.

```
C:\Amiga> ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB
C:\Amiga> ami68x -A LIBS=C:\Amiga\libs program
C:\Amiga> ami68x --whdload C:\Games\OscarAGA\OscarAGA.Slave
```

RAM: lives in the Windows temporary folder (`%TEMP%\ami68x-ram-0`; when starting
from a disk `ami68x-ram-0-boot`, empty at every start, and with several ami68x
open together one each: `-boot-2`, `-boot-3`...), ENV: and the
volume icons in `%USERPROFILE%\.ami68x`. Building it from Linux requires
mingw-w64 (`gcc-mingw-w64-x86-64`) and the SDL2 mingw package
(`SDL2-devel-2.x-mingw.tar.gz` from github.com/libsdl-org/SDL/releases):

```sh
make windows SDL2_WIN=SDL2-2.30.9/x86_64-w64-mingw32 PNG_WIN=prefisso   # -> ami68x.exe
```

`tools/build-windows.sh` does everything on its own (downloads SDL2, zlib and libpng,
checking their SHA-256, builds them and prepares `ami68x-windows.zip`), and the
`.github/workflows/windows.yml` workflow runs it on GitHub: when a
Release is published, the zip built from its tag is attached to it.

Download from: https://github.com/secur-hub/ami68x/releases/latest

`PNG_WIN`, optional, is the folder where zlib and libpng built with
mingw are installed (for the datatypes' PNG images). The result uses only
Windows system DLLs.

### On macOS (Apple Silicon and Intel)

The JIT writes x86-64 code, so on macOS too `ami68x` is an x86-64
binary: on Intel Macs it runs directly, on Apple Silicon Macs (M1, M2,
M3, M4...) through Rosetta 2, which in turn translates the code produced
by the JIT. Even so it is much faster than the pure interpreter on the ARM side
(here the interpreter is about 13 times slower than the JIT). A native ARM64 backend
is the next step, not least because Apple has announced that Rosetta 2 will remain
complete only until macOS 27.

```sh
xattr -dr com.apple.quarantine ami68x-macos     # the binary is not signed
softwareupdate --install-rosetta --agree-to-license   # se Rosetta manca
./ami68x -M DH0=wb31.hdf DH0:
```

`tools/build-macos.sh` (on a Mac, with the Xcode command-line tools
and cmake) downloads SDL2 and libpng, checking their SHA-256, builds them
statically for x86-64 and prepares `ami68x-macos.zip`; macOS 10.15 or
later is required. The `.github/workflows/macos.yml` workflow runs it on a GitHub
Intel runner, compiles the test programs with vbcc, runs the graphics suite,
and attaches the zip to the Releases. (It used to run on an Apple Silicon
runner, with the tests under Rosetta, but it was often queued until GitHub
cancelled the build.)

Tested under wine: the CPU tests (JIT and interpreter), the benchmarks with the
same results as on Linux, the `tests/run_gui.sh` suite (with
`AMI68X=ami68x.exe`, vbcc included) and Workbench 3.1 from ADF.

Example: the vbcc compiler from Aminet compiling an ordinary C program with
`printf` (headers and library from the `vbcc_target_m68k-amiga` package):

```
$ T=vbcc_target_m68k-amigaos/targets/m68k-amigaos
$ ami68x -A vbcc=vbcc_bin_amigaos68k -A vincludeos3=$T/include -A vlibos3=$T/lib \
         vbcc_bin_amigaos68k/bin/vc ciao.c -lmieee -o ciao
$ ami68x ciao uno "due parole"
Ciao da un programma C compilato da vbcc, eseguito da ami68x!
argc = 3, argv[0] = "ciao", argv[1] = "uno", argv[2] = "due parole"
...
```

With `-v`, `vc` shows the stages it launches as child processes:

```
$ ami68x -A vbcc=vbcc_bin_amigaos68k vbcc_bin_amigaos68k/bin/vc -v -cpu=68020 -nostdlib start.s primi.c -o primi
vasmm68k_mot -quiet -Fhunk -nowarn=62 "start.s" -o "T:t_1_0.o"
vbccm68k -quiet "primi.c" -o= "T:t_1_1.asm" -cpu=68020 ...
vasmm68k_mot -quiet -Fhunk -nowarn=62 "T:t_1_1.asm" -o "T:t_1_1.o"
vlink -bamigahunk ... -o primi
Size of executable: 744 bytes
delete quiet "T:t_1_0.o"
...
$ ami68x primi
Numeri primi sotto 20000: 2262 (somma 21171191)
```

Example with tracing:

```
$ ./ami68x -t tests/bin/hello
[exec.library] OpenLibrary(libName="dos.library", version=$25)
[exec.library]   = $40000f30
[dos.library] PutStr(str="Hello from the 68k! Running on Intel without emulating an Am")
...
```

## Tests

| Test | What it checks | Result |
|---|---|---|
| `tests/difftest.py` | single random instructions, 68k core against **Musashi** (`machine68k` package) | 15.000+ identical instructions, ~3.700 matching exceptions; the only differences are known Musashi bugs (32-bit-wide bitfields spanning 5 bytes, PACK/UNPK in memory) |
| `tests/jittest` | random blocks, **JIT against interpreter**; with `JITTEST_LOOP=1` the blocks become loops closed by `DBRA` (promoted registers) | 264.378 blocks (848.040 instructions) and 35.000 loops, 0 differences |
| `tests/amiga/selftest.c` | 67 checks: 32- and 64-bit arithmetic, bitfields, RawDoFmt, memory and pools, files and locks, ExNext, MatchFirst, ReadArgs, self-modifying code, math libraries, signals, variables, child processes (redirection, `Exit()`, `Delete`, nonexistent command) | 67/67, compiled for 68000 and for 68020 |
| `tests/amiga/fputest.c` | 68881 FPU code generated by GCC | 9/9 |
| `tests/unix/mmu.S` | a small test kernel for the NetBSD mode: MMU, bus errors and restarts, PTEST, user mode, MOVES, FSAVE, STOP | 37/37 |
| `tests/amiga/bench.c` | sieve, CRC32, quicksort, matmul, strings | checksums identical to Python, to vamos/Musashi and to native x86-64 |
| **vbcc 0.9h + vasm 1.9 + vlink 0.17** (Aminet, `dev/c/vbcc_bin_amigaos68k`) | the `vc` frontend launches the compiler, assembler and linker by itself, as child processes, and deletes the temporary files; the resulting executable runs under ami68x | output identical to the one computed in Python; the whole compilation takes about 35 ms |
| **vbcc + C library** (Aminet, `dev/c/vbcc_target_m68k-amiga`) | an ordinary C program with `printf`, `malloc`, `qsort`, `sprintf`, `fopen`/`fgets`, `argv` and `double` (via `-lmieee`) compiled by `vc` for 68000 | correct output; floating-point calculations go through `mathieeedoubbas`/`mathieeedoubtrans`, that is, through the native `libm` |
| **WHDLoad** (`tests/run_whd.sh`, in `make check`) | the WHDLoad QA suite (downloaded at test time, not in the repository) and the test Slaves in `tests/whd/` (CPU, chips, copper, AGA, NTSC, 31 kHz, audio, CD32, kickemu, saved states, patch lists, Turbo and automatic Turbo, steady colours, filters and fit), checked on the frames and the WAV | 324/324 QA tests; 176 checks |
| **LhA 2.15** (Aminet, `util/arc/lha_68k`) | original Amiga binary: creates, lists, verifies and extracts archives | archives read correctly by Linux's `lha`, files identical byte for byte; 290 KB compressed in 63 ms |

```sh
make test-programs   # builds the Amiga test programs (gcc-m68k-linux-gnu, pyelftools)
make check           # runs them with the JIT and with the interpreter, plus the LhA reader
                     # (archives of every method and level written by tools/gen_lha.py)
make difftest        # CPU contro Musashi e JIT contro interprete
```

The test programs are compiled with `m68k-linux-gnu-gcc` and converted to the
hunk format by `tools/elf2hunk.py`, with no need for an Amiga toolchain.

## Performance

The `tests/amiga/bench.c` benchmark (total time, best of 3, including startup
of about 2,5 ms):

| | 68000 code | 68020 code |
|---|---:|---:|
| vamos (Musashi CPU in C + OS in Python) | 2457 ms | 1302 ms |
| ami68x, interpreter only (`-i`) | 1128 ms | 633 ms |
| **ami68x, JIT** | **112 ms** | **74 ms** |
| same C compiled natively for x86-64 `gcc -O2` | — | 25 ms |

The JIT is about 20 times faster than Musashi and about 3 times slower than
optimised native code.

The `tests/amiga/benchflow.c` benchmark measures code that keeps jumping
between different blocks (branches inside a loop, one function call per
iteration, a loop with two `if`/`else`): there, keeping registers in x86
registers across blocks too matters a lot.

| `benchflow` | 68000 code | 68020 code |
|---|---:|---:|
| registers in x86 registers only within the block | 319 ms | 285 ms |
| **registers kept across blocks too** | **214 ms** | **178 ms** |

On real programs the system matters too: the
complete compilation of a GadTools program with vbcc (frontend,
compiler, assembler and linker as child processes) takes about 150 ms.
A callgrind profile had shown that a third of the time went
into the guest memory allocator and another third into `MOVEM` executed by the
C handler: now the allocator has quick lists by size and `MOVEM` is
translated inline.

## Current limitations

* **Partial graphical interface:** bitmap fonts only (no scalable/outline fonts); ASL's
  `FilterFunc`/`HookFunc`/`IntuiMsgFunc` hooks are ignored; of the layers created by the program there is as much as
  is needed to draw into them, move them and remove them (no backing store for
  smart refresh layers and no SuperBitMap on hand-made layers).
* **Cooperative multitasking:** tasks switch only inside system
  calls, so a pure computation loop that never calls the system does not
  yield the processor. Priorities work as in exec: the highest-priority
  ready task runs (round-robin among equals), and a `Signal()` or a
  message that wakes up a more important task starts it at the next system
  call. If
  all tasks are waiting for signals that nobody can send, ami68x reports it
  as an error.
* **Sound:** outside the WHDLoad mode no direct access to Paula
  (registers `$DFF0A0`...) and no recording; AHI hooks and audio.device messages arrive when the
  program calls the system, so a program that computes without ever
  calling it receives them late. Datatypes do not save (`SaveDTObjectA`),
  no animations or text.
* Shell scripts do not have `Alias`, interactive `Ask` or pipes;
  the original `C:Execute` requires a ROM CLI, so scripts
  go through the native interpreter.
* AmigaOS 3.1's `workbench.library` and `icon.library` live in the Kickstart
  ROM, not on the floppies: by default ami68x uses its own; the ones from disk
  run with `-L`. GELs show only Bobs (no hardware sprites
  and no collisions).
* FPU in IEEE double precision instead of 80 bits.
* Games and demos that access the hardware directly run when they are
  installed with WHDLoad (`--whdload`, see "WHDLoad games and demos"):
  there all the chips are emulated, with the interpreter and the 68000's
  cycles. Those that boot from a floppy without WHDLoad do not: ami68x
  recognises it and says so. Outside the WHDLoad mode, of the custom chips
  there are the registers and the blitter (for programs such as Deluxe
  Paint IV), of the CIAs what Workbench games need, not the copper,
  sprites or Paula. To
  programs that check for it, ami68x presents itself as a machine without
  custom chips (there is the `draco.resource`, as on the DraCo).

## Next steps

1. Native ARM64 backend, for Apple Silicon macOS (today via Rosetta 2) and
   Raspberry Pi.
2. Minimal CIA and Paula, for module players such as HippoPlayer.
3. WHDLoad: more games and demos tried (what is there already is in
   "WHDLoad games and demos" and in [WHDLOAD.en.md](WHDLOAD.en.md)); more
   slots for saved states.

## Structure

```
src/cpu.c, fpu.inc   decoder and handlers 68000/68020/68881
src/translate.c      block cache, self-modifying code, dispatcher
src/jit_x64.c        backend x86-64
src/mem.[ch]         guest address space
src/os*.c            exec, dos, utility, math, timer: native AmigaOS
src/os_task.c        multitasking: exec tasks on coroutines, scheduler, timers
src/dos_handler.inc  AmigaDOS handlers from disk: mount, DosList, packets
src/adffs.inc        OFS/FFS filesystem for ADF/HDF images (also RDB)
src/win32.c, src/win/ Windows: compat.h (POSIX on Win32), mmap/fibers/exceptions
src/hunk.c           executable loader (LoadSeg)
src/gfx.c            graphics.library: drawing on canvases or planar BitMaps
src/intuition.c      intuition.library: screens, windows, IDCMP, gadgets
src/gadtools.inc     gadtools.library: gadgets and menus
src/boopsi.inc       BOOPSI: classes, objects, system classes
src/asl.inc          asl.library: file, font and screen mode requesters
src/console.inc      CON:/RAW: console windows
src/rtg.inc          cybergraphics.library: RTG modes, pixel arrays, chunky bitmaps
src/audio.c          mixer, audio.device, ahi.device
src/iffparse.c       iffparse.library
src/datatypes.inc    datatypes.library: picture, sound and text classes
src/amigaguide.inc   AmigaGuide documents (amigaguide.datatype)
src/colorwheel.inc   colorwheel.gadget and gradientslider.gadget
src/dtformats.c      decoding of ILBM, PNG, GIF, BMP, 8SVX, WAV
src/lha.c            reading LhA archives (the icon sets from Aminet)
src/whd_slave.c      WHDLoad: reading and checking Slaves (--whdinfo)
src/whd_resload.c    WHDLoad: --whdload mode, memory, resload tower, Control
src/whd_files.c      WHDLoad: resload file functions
src/whd_patch.c      WHDLoad: Patch, PatchSeg and Relocate
src/whd_cpu.c        WHDLoad: exceptions, interrupts, access faults, FullChip, Protect*
src/whd_chips.c      WHDLoad: clock, VBL, CIAs, keyboard
src/whd_display.c    WHDLoad: copper, bitplanes, sprites, window, AGA
src/whd_paula.c      WHDLoad: Paula's audio DMA, ADKCON, filter
src/whd_input.c      WHDLoad: joystick, gamepad and mouse
src/whd_state.c      WHDLoad: the game's state saved and loaded, the six slots
src/whd_panel.c      WHDLoad: the states' panel and the question at the start
src/decrunch.c       WHDLoad: RNC, Imploder, TPWM, Crunch-Mania decrunchers
src/whd_vfs.c        WHDLoad: Data= as an LhA or Zip archive (deflate)
src/whd_kick.c       WHDLoad: kickemu, the user's Kickstart at the ROM's address
src/unix_cpu.c       NetBSD: 68030 with MMU (cpu.c compiled a second time), bus errors
src/unix_mmu.inc     NetBSD: PMOVE, PTEST, PFLUSH, MOVES
src/unix_hw.c        NetBSD: chips, clock, serial port, IDE, kernel loader
src/unix_disp.c      NetBSD: screen, keyboard and mouse (-g)
src/chip_custom.c    custom chips: registers at $DFF000 (MMIO faults) and blitter
src/chip_host.c      CIAs, JOYxDAT and POTGOR outside WHDLoad, from host input
src/lowlevel.c       native lowlevel.library (ReadJoyPort, GetKey, ElapsedTime)
src/cputime.c        68000 cycles of the instructions (the clock of WHDLoad mode)
src/display_sdl.c    native windows, input and message boxes with SDL2
src/hd_scale.c       the HD filter of the WHDLoad games
src/gpu_d3d11.c      the Ultra filter (Windows, Direct3D 11); its passes in src/ultra,
                     compiled by tools/ultra-shaders.py
src/font8x8.c        8x8 font (generated by tools/gen_font.py)
src/app_icon.inc     the 48x48 logo for the windows (from tools/gen_logo.py, which
                     also makes dist/windows/ami68x.ico, the icon of ami68x.exe)
src/lvo_tables.c     jump tables generated from the .fd files
libs/                Cloanto's workbench.library 40.5 (free download, not part of ami68x)
tools/               gen_lvo.py, elf2hunk.py, mkadf.py (makes ADF/HDF), gen_lha.py (LhA archives
                     for the tests), gen_icon.py, get-wblib.sh
                     (downloads Cloanto's workbench.library); tools/fd: .fd files missing from amitools
tests/               difftest.py, jittest.c, cputest.c, Amiga test programs
```
