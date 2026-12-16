ami68x per Windows a 64 bit (Intel/AMD).

**ami68x-windows.zip** contiene:
- `ami68x.exe`: un file unico, niente da installare (SDL2 e libpng sono dentro, usa solo DLL di sistema)
- `libs/workbench.library`: la 40.5 di Cloanto, offerta in download gratuito su [amigaforever.com](https://www.amigaforever.com/classic/download/); i diritti restano di Cloanto
- `LEGGIMI.txt`: istruzioni (in inglese `README.txt`)

Dal Prompt dei comandi o da PowerShell, nella cartella di `ami68x.exe`:

```
ami68x.exe programma_amiga [argomenti...]
ami68x.exe -L workbench.library -A LIBS=libs -M DF0=Workbench.adf DF0:C/LoadWB
ami68x.exe -M DF0=Workbench.adf DF0:C/Dir DF0: ALL
```

Il dischetto Workbench (ADF) non è incluso: serve il proprio.

Windows può avvisare che il programma non è firmato (SmartScreen): "Ulteriori informazioni" → "Esegui comunque".

Cosa c'è: CPU 68000/68020/68881 con JIT x86-64, exec/dos multitasking, Intuition e GadTools con finestre native, ASL, BOOPSI, font, icon.library, audio, datatypes, MUI, reqtools, handler AmigaDOS, dischetti e hard disk ADF/HDF, il Workbench 3.1 vero da `workbench.library`.

Limiti: le icone del Workbench ancora non si trascinano; niente programmi che accedono direttamente all'hardware Amiga (servono un emulatore completo).
