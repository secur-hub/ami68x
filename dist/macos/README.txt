ami68x for macOS (Apple Silicon M1/M2/M3/M4... and Intel)
==========================================================

ami68x runs Amiga 68k programs by translating them into Intel code and
reimplementing AmigaOS: every Amiga window becomes a Mac window.
ami68x is a single file: there is nothing to install (SDL2 is built in).

The program is x86-64: on Intel Macs it runs directly, on Macs with Apple
Silicon (M1 and later) it runs through Rosetta 2, which in turn translates
the Intel code produced by ami68x. It is still much faster than
interpreting the 68k on the ARM processor. macOS 10.15 or later is required.

First start, from Terminal, in the folder extracted from the zip:

  xattr -dr com.apple.quarantine .     # the downloaded file is not signed
  softwareupdate --install-rosetta --agree-to-license   # only on Apple Silicon,
                                                         # if Rosetta is missing
  ./ami68x amiga_program [arguments...]

(Without Rosetta, Terminal answers "Bad CPU type in executable".)

The easiest way: ./ami68x with no arguments, or a double click on ami68x
in the Finder (a Terminal opens too). The "ami68x settings" window opens:
choose the Workbench disk (your wb31.hdf, or the Workbench.adf floppy), if
you like the Work: folder, the Kickstart ROMs folder, the icons and how the
games look, then "Start the Workbench". From then on the Workbench starts
at once; to come back to the settings hold Shift while you start it (or
./ami68x --settings). "Start a game..." starts a WHDLoad game (its .slave,
its icon or its .lha). Files and folders can also be dropped onto the
window. The choices are in ~/.ami68x/ami68x.prefs. A damaged disk, or one
with no Workbench, the window tells you with a message as soon as you
choose it.

  ./ami68x disk.adf       a disk with the Workbench starts; another disk
                          goes into the Workbench of the settings
  ./ami68x Game.slave     the WHDLoad game
  ./ami68x Game.lha       the WHDLoad game as downloaded: unpacked once
                          into ~/.ami68x/WHDLoad/Game, then started

The real Workbench 3.1, from the Workbench floppy (ADF) that you own:

  ./ami68x -L workbench.library -A LIBS=libs -M DF0=Workbench.adf DF0:C/LoadWB

A whole system disk (HDF, for example with AmigaOS 3.1 installed by the
Installer from your floppies): it runs the Startup-Sequence, User-Startup,
IPrefs and LoadWB like an Amiga.

  ./ami68x -M DH0=wb31.hdf DH0:

A hard disk with AmigaOS 3.1 installed from YOUR floppies (the Install,
Workbench, Locale, Extras, Fonts and Storage 3.1 ADFs, for example from
Amiga Forever), with freeware programs from Aminet and the Workbench in
Italian: you need Python 3 (python.org, or
the Homebrew one), then

  python3 tools/crea-hdf-wb31.py --adf folder-with-the-adfs --out wb31.hdf
  ./ami68x -M DH0=wb31.hdf DH0:

  The script runs the original Installer (pressing its buttons by
  itself; with --interattivo you press them), downloads Directory Opus 5,
  NoWinED, MUI 3.8, SnoopDos, ToolManager and others from Aminet, and sets
  up icons and the ToolManager bar. As the backdrop it uses
  ami68x-sfondo.png, which is here next to this file (--sfondo image.png
  for a backdrop of your own): a picture 640 pixels wide or more fills
  the Workbench window, scaled.
  The Workbench has 256 colours, the first 8 from MagicWB (the icons of
  MUI and of other MagicWB-style programs look right, and Directory Opus
  has its own colours); --senza-magicwb keeps the 4 greys of 3.1.
  On an HDF made earlier: Prefs > ScreenMode, Colori 256 (256 colours),
  Salva (Save).
  It also puts the NewIcons and GlowIcons icon sets in DH0:Icone, where
  -I finds them by itself:

  ./ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:
  The HDF contains AmigaOS, which belongs to Cloanto: it is for personal use.

  Double-click the icons to open drawers and launch programs; icons can
  be dragged with the mouse. Move windows by dragging the title bar,
  resize them with the gadget at the bottom right, and the right mouse
  button (or a two-finger click on the trackpad) opens the menus next to
  the pointer; with -b they go back to the title bar.
  Workbench > Fine... (Quit...) or the close gadget of the Workbench window
  ask whether to close everything: with Esci (Quit) ami68x exits.
  The folder you start ami68x from becomes the Work: disk. The other
  .adf and .hdf files in that folder appear on the Workbench as inserted
  disks (DF1:, DF2:..., the .hdf files in DH0:...). With -n they are not
  mounted.
  Colour icons (GlowIcons and NewIcons) are shown in their true colours;
  with -I NewIcons46.lha (included) all icons are replaced by the set's.

The AmigaOS 3.1 commands from the floppy:

  ./ami68x -M DF0=Workbench.adf DF0:C/Dir DF0: ALL

Games and demos installed with WHDLoad (the directory with the Slave, the
data and the icon, as the installs from whdload.de): they start without
WHDLoad, which is not needed and not included; the Amiga's chips are
emulated for them.

  ./ami68x --whdload Games/OscarAGA/OscarAGA.Slave
  ./ami68x --whdload Games/OscarAGA/OscarAGA.info
  (the icon's tool types are the options)

  Or a double click on the game's icon from the Workbench, on an HDF too.
  At the top of the game's window there are Save state, Load state and
  Full screen: the state goes to a file next to the Slave
  (OscarAGA.state), one per game, and stays from one game to the next.
  The CPU button switches from A500 to Auto (four times as fast only
  when the game is late) and to x4 (Turbo, always): for games that are
  jerky at 7 MHz (Monkey Island). The choice is remembered for each game,
  in a .ami68x file next to the Slave.
  Monkey Island: the pixels of one of the room's colours pulse with the
  pointer, as on an Amiga; the button Colours: steady keeps them still
  (also remembered in the .ami68x file).
  The Filter button changes how the picture looks: HD (the default:
  the edges rebuilt, smooth at the screen's resolution), super (the dithering melted, the pixels' stairs
  softened but not rounded, clean edges), CRT (a television's lines and softness, the dithering
  melts as on an Amiga plugged into a TV), sharp (clean pixels), smooth
  (the pixels' stairs
  rounded) and soft (blurred). The Fit button: stretch (the default: over
  the whole screen, without black bars), frame (the whole picture, with
  the border) and zoom (only the game's picture, with its proportions).
  The two buttons
  change only the game being played, and the filter is remembered for
  that game (in the .ami68x file); the default of every game (HD
  and stretch, unless you change it) is in the ami68x settings (in the
  file ~/.ami68x/whdload.prefs);
  choose in the window, then F12 for full screen.
  F12 or Alt+Return: full screen and back (the bar goes away).
  F11: frees the mouse the game has taken, to reach the buttons; a
  click in the window takes it again.
  The Slave's quit key (F10 when it names none) or closing the window
  quits.
  Joystick: the gamepad, or the arrow keys with Ctrl as fire and right Alt
  as second button (with the JoyKeys option).
  Options (tool types or command line): AGA, ECS, NTSC, PAL, FullScreen,
  Blend, Turbo (or Turbo=2..8, Turbo=Auto), NoTurbo, SteadyColors,
  Filter=, Fit=, JoyKeys, NoJoyKeys, QuitKey=, Custom1=..Custom5=, Data=.
  Slaves that want the Kickstart (as North & South or Another World) use
  the ROM you own (from Amiga Forever, for instance), put in
  ~/.ami68x/Kickstarts
  or in the Workbench's DEVS:Kickstarts; kick34005.A500 and
  amiga-os-130.rom (encrypted too, with rom.key next to it) both work.
  ami68x contains no Kickstart.

Useful options:
  -A NAME=folder     an assign, e.g. -A Work=/Users/me/Amiga
  -M DF0=file.adf    mounts a floppy (ADF) or a hard disk (HDF)
  -n                 do not mount the other .adf/.hdf files in the folder
  -L name.library    use the library from LIBS: instead of the ami68x one
  -z 1               windows at original size (default 2)
  -w                 start the program as if from the Workbench
  -b                 menus on the title bar instead of next to the pointer
  -I set             icons from a set (folder or .lha archive)

Where things are:
  SYS:   the folder you start ami68x from (or the booted disk)
  RAM:   $TMPDIR/ami68x-ram-<user>
  ENV:   ~/.ami68x/env

libs/workbench.library is version 40.5 from Cloanto, which offers it as a
free download at https://www.amigaforever.com/classic/download/ ; the
rights remain with Cloanto. The Workbench floppy is not included.

NewIcons46.lha is NewIcons 4.6 by the NewIcons Team (Eric Sauvageau, Phil
Vedovatti), exactly as downloaded from Aminet (util/wb/NewIcons46.lha):
freeware, freely distributable as an intact archive: it is included as is.
With
  ./ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:
all the Workbench icons are replaced by those of the set. The GlowIcons
set (StandardGlowIcons) is not included: it can be downloaded from Aminet
(pix/gicon), or tools/crea-hdf-wb31.py puts it in the HDF.

libs/icon.library is version 46.4 from IconLib (freeware by Peter
Keunecke, Aminet util/libs/IconLib_46.4.lha). Try it by adding
-L icon.library; it is experimental: by default ami68x uses its own,
which shows GlowIcons and NewIcons in colour.

Source code: https://github.com/secur-hub/ami68x
