ami68x for Windows (64-bit, Intel/AMD)
======================================

ami68x runs Amiga 68k programs by translating them into Intel code and
reimplementing AmigaOS: every Amiga window becomes a Windows window.
ami68x.exe is a single file: there is nothing to install (SDL2 is built in).
It opens no black console window. From the Command Prompt and PowerShell
you type "ami68x" (in PowerShell ".\ami68x"), with no ".exe": that runs
ami68x.com, which makes the prompt wait and shows what it writes there
(keep the two in the same folder).

The easiest way: double-click ami68x.exe. The first time the "ami68x
settings" window opens: choose the Workbench disk (your wb31.hdf, or the
Workbench.adf floppy), if you like the Work: folder, the Kickstart ROMs
folder, the icons and how the games look, then "Start the Workbench".
From then on the double click opens the Workbench at once; to come back
to the settings hold Shift while you start it (or ami68x.exe --settings).
"Start a game..." starts a WHDLoad game (its .slave, its icon or its
.lha). Files and folders can also be dropped onto the window. The choices
are in %USERPROFILE%\.ami68x\ami68x.prefs. Started with a double click,
ami68x writes its messages into %USERPROFILE%\.ami68x\ami68x.log (a game
started from the Workbench into whdload.log, in the same folder, with no
console opening), and when it stops with an error a window shows the last
lines. A damaged disk, or one with no Workbench, the window tells you with
a message as soon as you choose it.

Double click on Amiga files: in the settings, "Open them with ami68x" makes
a double click open .adf, .hdf, .slave and .lha files with ami68x (the
.lha ones only when WinRAR or 7-Zip has not taken them), and adds
"Open with ami68x" to the right-click menu and ami68x to "Send to" (for
the Amiga programs, which have no extension). No administrator is needed;
"Remove the association" takes it all away. If Windows still opens .adf
files with another program: right click, Open with, Choose another app,
ami68x, Always. Files can also be dropped onto the icon of ami68x.exe.
  - a Slave (or the icon of a WHDLoad game) starts the game;
  - the .lha archive of a WHDLoad game (as downloaded) is unpacked once
    into %USERPROFILE%\.ami68x\WHDLoad\<name> and the game starts;
    unpacked again only when the archive changes, the saves stay; an
    archive with no game: it asks whether to unpack it beside it;
  - a disk with the Workbench (with C/LoadWB) starts as the Workbench;
  - another disk goes into your Workbench, in DF1: (or DF0:) or DH1:;
  - a floppy that is not AmigaDOS (a game that boots by itself) is
    refused: the games run installed with WHDLoad;
  - an Amiga program starts as from the CLI, and the black window stays
    open until a key is pressed.

With arguments, use it from the Command Prompt or from PowerShell, in the
folder of ami68x.exe (in PowerShell type .\ami68x instead of ami68x):

  ami68x amiga_program [arguments...]

The real Workbench 3.1, from the Workbench floppy (ADF) that you own:

  ami68x -L workbench.library -A LIBS=libs -M DF0=Workbench.adf DF0:C/LoadWB

  Double-click the icons to open drawers and launch programs (Shell,
  MultiView, Clock...); icons can be dragged with the mouse. Amiga
  windows do not have the Windows frame: move them by dragging the title
  bar, resize them with the gadget at the bottom right, and the right
  mouse button opens the menus next to the pointer (a quick click leaves
  them open and the next click makes the choice; with -b they go back to
  the title bar). The main Workbench window has sliders; Workbench >
  Backdrop and then Window > Snapshot > Window turn it back into a backdrop.
  MultiView opens pictures, sounds and text files. The floppy is loaded
  into memory at startup (changes are still written to the .adf file
  right away), so drawers open without any wait.
  The first click on an inactive window already counts: double-clicking
  an icon works even if its window was not selected.
  The folder you start ami68x.exe from becomes the Work: disk.
  The other .adf (and .hdf) files in that folder appear on the Workbench
  as inserted disks, in DF1:, DF2:... (the .hdf files in DH0:...): just
  copy them there before starting. With -n they are not mounted.
  Colour icons (GlowIcons, like those of AmigaOS 3.2, and NewIcons) are
  shown in their true colours, even while being dragged: just put them
  in the drawers, Picasso96 is not needed. Windows also have the zoom
  gadget next to the depth gadget.
  Before LoadWB, IPrefs from the floppy is started (not with -p), which
  applies the saved preferences: with WBPattern from the Extras
  floppy, Workbench windows and drawers can have a backdrop pattern or
  picture (IFF, GIF, PNG...), even in true colour: copy the Extras ADF to
  the folder of ami68x.exe, open it from the Workbench, Prefs, WBPattern,
  and with Save the window backdrops change at once. Workbench > Fine...
  (Quit...) or the close gadget of the Workbench window ask whether to
  close everything: with Esci (Quit) ami68x exits. The preferences are
  kept in %USERPROFILE%\.ami68x\env\sys.

A hard disk with AmigaOS 3.1 installed from YOUR floppies (the Install,
Workbench, Locale, Extras, Fonts and Storage 3.1 ADFs, for example from
Amiga Forever), with freeware programs from Aminet and the Workbench in
Italian: you need Python 3 (python.org), then

  py tools\crea-hdf-wb31.py --adf C:\folder\with\the\adfs --out wb31.hdf
  ami68x -M DH0=wb31.hdf DH0:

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

  ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:
  The HDF contains AmigaOS, which belongs to Cloanto: it is for personal use.

The AmigaOS 3.1 commands from the floppy:

  ami68x -M DF0=Workbench.adf DF0:C/Dir DF0: ALL
  ami68x -M DF0=Workbench.adf DF0:C/Info

Games and demos installed with WHDLoad (the directory with the Slave, the
data and the icon, as the installs from whdload.de): they start without
WHDLoad, which is not needed and not included; the Amiga's chips are
emulated for them.

  ami68x --whdload Games\OscarAGA\OscarAGA.Slave
  ami68x --whdload Games\OscarAGA\OscarAGA.info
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
  the edges rebuilt, smooth at the screen's resolution), ultra
  (contours, shades and light redrawn by the graphics card; HD if the
  card cannot), super (the dithering melted, the pixels' stairs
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
  file %USERPROFILE%\.ami68x\whdload.prefs);
  choose in the window, then F12 for full screen.
  F12 or Alt+Return: full screen and back (the bar goes away).
  F11: frees the mouse the game has taken, to reach the buttons; a
  click in the window takes it again.
  The Slave's quit key (F10 when it names none) or closing the window
  quits.
  Joystick: the gamepad, or the arrow keys with Ctrl as fire and right Alt
  as second button (NoJoyKeys leaves them to the keyboard).
  Options (tool types or command line): AGA, ECS, NTSC, PAL, FullScreen,
  Blend, Turbo (or Turbo=2..8, Turbo=Auto), NoTurbo, SteadyColors,
  Filter=, Fit=, JoyKeys, NoJoyKeys, QuitKey=, Custom1=..Custom5=, Data=.
  Slaves that want the Kickstart (as North & South or Another World) use
  the ROM you own (from Amiga Forever, for instance), put in
  %USERPROFILE%\.ami68x\Kickstarts
  or in the Workbench's DEVS:Kickstarts; kick34005.A500 and
  amiga-os-130.rom (encrypted too, with rom.key next to it) both work.
  ami68x contains no Kickstart.

Useful options:
  -A NAME=folder     an assign, e.g. -A Work=C:\Amiga\Work
  -M DF0=file.adf    mounts a floppy (ADF) or a hard disk (HDF)
  -n                 do not mount the other .adf/.hdf files in the folder
  -L name.library    use the library from LIBS: instead of the ami68x one
  -z 1               windows at original size (default 2)
  -w                 start the program as if from the Workbench
  -b                 menus on the title bar instead of next to the pointer

Environment variables:
  set AMI68X_HOSTFRAME=1   gives the windows back their Windows frame

Where things are:
  SYS:   the folder you start ami68x.exe from
  RAM:   %TEMP%\ami68x-ram-0
  ENV:   %USERPROFILE%\.ami68x\env

libs\workbench.library is version 40.5 from Cloanto, which offers it as a
free download at https://www.amigaforever.com/classic/download/ ; the
rights remain with Cloanto. The Workbench floppy is not included.

NewIcons46.lha is NewIcons 4.6 by the NewIcons Team (Eric Sauvageau, Phil
Vedovatti), exactly as downloaded from Aminet (util/wb/NewIcons46.lha):
freeware, freely distributable as an intact archive: it is included as is.
With
  ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:
all the Workbench icons are replaced by those of the set. The GlowIcons
set (StandardGlowIcons) is not included: it can be downloaded from Aminet
(pix/gicon), or tools\crea-hdf-wb31.py puts it in the HDF.

libs\icon.library is version 46.4 from IconLib (freeware by Peter
Keunecke, Aminet util/libs/IconLib_46.4.lha). Try it by adding
-L icon.library; it is experimental (some GlowIcons may come out empty):
by default ami68x uses its own, which shows GlowIcons and NewIcons in
colour.

Windows may warn that the program is not signed (SmartScreen):
"More info" -> "Run anyway".

Source code: https://github.com/secur-hub/ami68x
