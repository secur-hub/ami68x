ami68x for 64-bit Windows (Intel/AMD).

**ami68x-windows.zip** contains:
- `ami68x.exe`: a single file, nothing to install (SDL2 and libpng are built in, it uses only system DLLs)
- `ami68xw.exe`: for the double click, it starts ami68x.exe without the console window
- `libs/workbench.library`: version 40.5 from Cloanto, offered as a free download at [amigaforever.com](https://www.amigaforever.com/classic/download/); the rights remain with Cloanto
- `README.txt`: instructions (in Italian `LEGGIMI.txt`)

From the Command Prompt or from PowerShell, in the folder of `ami68x.exe`:

```
ami68x.exe amiga_program [arguments...]
ami68x.exe -L workbench.library -A LIBS=libs -M DF0=Workbench.adf DF0:C/LoadWB
ami68x.exe -M DF0=Workbench.adf DF0:C/Dir DF0: ALL
ami68x.exe --whdload Games\OscarAGA\OscarAGA.Slave
```

The Workbench floppy (ADF) is not included: you need your own.

Windows may warn that the program is not signed (SmartScreen): "More info" → "Run anyway".

What's in it: 68000/68020/68881 CPU with x86-64 JIT, multitasking exec/dos, Intuition and GadTools with native windows, ASL, BOOPSI, fonts, icon.library, audio, datatypes, MUI, reqtools, AmigaDOS handlers, ADF/HDF floppies and hard disks, the real Workbench 3.1 from `workbench.library`; games and demos installed with WHDLoad (custom chips, CIAs and audio emulated for them, AGA, kickemu with the user's Kickstart), with the window's bar to save and load the state and go full screen.

Limitations: games that access the Amiga hardware directly run when they are installed with WHDLoad; those that boot from a floppy do not.
