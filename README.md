**Italiano** | [English](README.en.md) · [Note di rilascio / Release notes](RELEASES.md) · [WHDLoad](WHDLOAD.md)

<p align="center"><img src="dist/logo/ami68x.png" width="200" alt="ami68x"></p>

# ami68x — Run Amiga Native on Windows and macOS X on Intel

ami68x esegue programmi AmigaOS 68k (eseguibili *hunk*) direttamente su Windows, macOS e Linux (x86-64), e fa girare anche i giochi e
le demo installati con WHDLoad ([più sotto](#giochi-e-demo-whdload)).
Non emula un Amiga intero come fa UAE: lavora come Rosetta sui Mac.

* il **codice 68k del programma** viene tradotto in codice x86-64 nativo (JIT);
* le **chiamate al sistema operativo** (exec, dos, utility, math…) non vengono
  emulate: arrivano a implementazioni in C che usano direttamente i file, la
  memoria e il terminale dell'host.

```
  programma Amiga (68000/68020/68881)
          │  jsr -48(a6)   ← Write() di dos.library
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

## Con un doppio clic: la finestra delle impostazioni

![La finestra Impostazioni di ami68x](docs/impostazioni.png)

Senza argomenti (un doppio clic sull'icona di `ami68x.exe`, o `ami68x` da
solo) ami68x apre la finestra **Impostazioni di ami68x**, dove si sceglie:

* il **disco del Workbench**: un HDF con AmigaOS installato (come quello di
  `tools/crea-hdf-wb31.py`: parte con `-M DH0=… DH0:`) o il dischetto
  Workbench 3.1 come ADF (parte con `libs/workbench.library` accanto ad
  ami68x);
* la **cartella Work:**: i suoi `.adf` e `.hdf` diventano dischi inseriti;
  vuota, è la cartella di ami68x;
* la **cartella delle ROM Kickstart** che possiedi, per i giochi WHDLoad che
  ne chiedono una (si aggiunge ad `AMI68X_KICKSTARTS`);
* le **icone del Workbench**: quelle del disco, NewIcons (`NewIcons46.lha`,
  nello zip) o GlowIcons (`StandardGlowIcons.lha` accanto ad ami68x o in
  `DH0:Icone`, con le NewIcons come riserva). GlowIcons non è nello zip: è
  una raccolta di molti autori e il suo readme non ne permette la
  ridistribuzione; scegliendolo, se manca, la finestra chiede di scaricarlo
  da Aminet e lo mette accanto ad ami68x;
* che cosa fare quando un gioco parte e ha uno **stato salvato**: chiedere,
  riprendere da lì o cominciare dall'inizio;
* come si vedono i **giochi WHDLoad**: filtro, formato e schermo intero, nello
  file `whdload.prefs` (`FullScreen=Yes` fa partire i giochi a schermo
  intero, come l'opzione `FullScreen`). È la scelta di base di tutti i
  giochi, avviati da qui, dal Workbench o dalla riga di comando: senza
  file, filtro *HD* e formato *pieno*.

**Scegli...** apre la finestra di scelta del sistema (Esplora risorse su
Windows, il Finder su macOS, zenity o kdialog su Linux); file e cartelle si
possono anche trascinare sulla finestra, sul campo giusto (un `.hdf` o `.adf`
va da solo nel Workbench, una cartella in Work:). Il clic destro su un valore
torna indietro. **Avvia il Workbench** (o Invio) salva e lo avvia; **Avvia un
gioco...** salva e fa partire un gioco WHDLoad, scelto o trascinato (il suo
`.slave`, la sua icona o il suo archivio `.lha`); **Esci** (o Esc) chiude senza avviare niente.

Con la casella *Al prossimo avvio apri subito il Workbench* (attiva di
base), dal doppio clic seguente il Workbench parte direttamente, senza
finestra. Per tornare alle impostazioni: tieni premuto **Maiusc** mentre
ami68x parte (Windows e macOS), oppure `ami68x --impostazioni` (anche
`--settings`). Le scelte stanno in `~/.ami68x/ami68x.prefs` (su Windows
`%USERPROFILE%\.ami68x\ami68x.prefs`), righe `Workbench=`, `Work=`,
`Kickstarts=`, `Icons=` e `AutoStart=`.

Un disco che non ha il Workbench (manca `C/LoadWB`, o non è un disco
AmigaDOS: un file rovinato o incompleto, o un gioco che parte da solo dal
dischetto) la finestra lo dice subito con un messaggio, quando lo scegli,
quando lo trascini e quando premi **Avvia il Workbench**. Partito con un
doppio clic, senza console, ami68x scrive i suoi messaggi in
`~/.ami68x/ami68x.log` (e un gioco avviato dal Workbench in
`~/.ami68x/whdload.log`); se il Workbench o un gioco si fermano con un
errore (codice 10 o più), una finestra ne mostra le ultime righe. Su
Windows un gioco avviato dal Workbench non apre più una finestra di console
dietro di sé. Tenendo premuto Maiusc all'avvio, la finestra delle
impostazioni viene davanti alle altre.

### Doppio clic su .adf, .hdf, .slave e .lha

Su Windows il pulsante **Associa ad ami68x** (riga *.adf .hdf .slave .lha*
delle impostazioni) fa aprire questi file ad ami68x con un doppio clic, con
il loro nome e l'icona di ami68x. Gli archivi `.lha` (e `.lzh`) li prende
solo se nessun altro programma li apre già: con WinRAR o 7-Zip il doppio
clic resta a loro, e ami68x è in *Apri con* e in **Apri con ami68x**. Aggiunge anche **Apri con
ami68x** al menu del tasto destro di ogni file (su Windows 11 sotto *Mostra
altre opzioni*) e ami68x a **Invia a**, per i programmi Amiga, che non hanno
estensione. Tutto sta in `HKEY_CURRENT_USER`: non serve l'amministratore, e
**Togli l'associazione** lo toglie. Se un altro programma (WinUAE, per
esempio) era già stato scelto per gli `.adf`, Windows può continuare a usare
quello: tasto destro, *Apri con*, *Scegli un'altra app*, ami68x, *Usa
sempre*. Gli stessi file si possono anche trascinare sull'icona di
`ami68x.exe` (e su ogni sistema: `ami68x disco.adf`, `ami68x Gioco.slave`,
`ami68x Gioco.lha`).

Cosa succede:

* uno **Slave** (`.slave`, o l'icona `.info` di un gioco WHDLoad) fa partire
  il gioco, come `--whdload`;
* un **archivio LhA di un gioco WHDLoad** (`.lha` o `.lzh`, come si scarica
  da Internet) viene estratto una volta sola in `~/.ami68x/WHDLoad/<nome>`
  (su Windows `%USERPROFILE%\.ami68x\WHDLoad\<nome>`) e il gioco parte da
  lì: dalla sua icona, se c'è, così valgono i suoi tooltype, se no dal suo
  Slave. Le volte dopo parte subito; l'archivio viene estratto di nuovo solo
  se cambia (un'altra versione), sopra la cartella di prima, e i salvataggi
  del gioco restano. Un archivio senza Slave (un programma, non un gioco):
  ami68x chiede se estrarlo in una cartella accanto all'archivio, e poi la
  apre;
* un **disco con il Workbench** (un `.adf` o `.hdf` con `C/LoadWB`) parte
  come Workbench; anche i dischetti dei programmi con il `LoadWB` della 1.2 o
  della 1.3 (Deluxe Paint IV);
* un **altro disco** (dati, programmi) entra nel Workbench delle
  impostazioni, in `DF1:` (o `DF0:` se il Workbench è un HDF) o in `DH1:`;
  più file insieme entrano tutti; senza un Workbench scelto si apre la
  finestra delle impostazioni, e il disco aspetta lì;
* un **dischetto che non è AmigaDOS** (un gioco o una demo che parte da sola
  dal boot) viene rifiutato con un messaggio: ami68x non emula un Amiga
  intero, i giochi girano installati con WHDLoad;
* un **programma Amiga** (da *Invia a* o trascinato sull'icona) parte come
  dal CLI; la sua finestra nera resta aperta finché non premi un tasto, così
  si legge quello che ha scritto.

## Giochi e demo WHDLoad

| Oscar AGA (A1200), con la barra della finestra | The Addams Family |
|---|---|
| ![Oscar AGA con la barra della finestra](docs/whd-barra.png) | ![The Addams Family](docs/whd-addams.png) |

| North & South (Kickstart 1.3 dell'utente) | Another World in italiano: la ruota dei codici (Kickstart 1.3 dell'utente) |
|---|---|
| ![North & South](docs/whd-northsouth.png) | ![Another World](docs/whd-anotherworld.png) |

| The Settlers: l'introduzione (Kickstart 1.3 dell'utente) | The Settlers: la partita |
|---|---|
| ![The Settlers, l'introduzione](docs/whd-settlers-intro.png) | ![The Settlers, la partita](docs/whd-settlers.png) |

I giochi e le demo installati con WHDLoad (la cartella con lo Slave, i dati
e l'icona, come le installazioni di whdload.de) partono in ami68x senza
WHDLoad: le funzioni resload, la CPU sui cicli di un 68000 vero, i chip
custom (copper, bitplane, sprite, blitter, audio della Paula) e i CIA sono
di ami68x. Il codice di WHDLoad non serve e non è incluso. Tutte le 324
prove della suite QA di WHDLoad passano. Il progetto e ogni dettaglio sono
in [WHDLOAD.md](WHDLOAD.md).

```sh
ami68x --whdload OscarAGA/OscarAGA.Slave        # lo Slave
ami68x --whdload OscarAGA/OscarAGA.info         # l'icona: i suoi tooltype sono le opzioni
ami68x --whdload Gioco.slave Data=gioco.lha Custom1=1 NTSC
ami68x --whdinfo Gioco.slave                    # cosa chiede: memoria, tasti, Kickstart
```

Su Windows `ami68x --whdload C:\Giochi\OscarAGA\OscarAGA.Slave`, oppure
un doppio clic sull'icona del gioco dal Workbench, anche su un HDF o un ADF:
il gioco si apre nella sua finestra.

**La barra della finestra.** In cima alla finestra del gioco ci sono
**Salva stato**, **Carica stato**, **Schermo intero (F12)** e **CPU: A500**,
che passa a **CPU: Auto** (il 68000 quattro volte più veloce solo quando
il gioco è in ritardo) e a **CPU: x4 (Turbo)** (sempre), come con una
scheda acceleratrice, per i giochi che su un A500 vanno a scatti (The
Secret of Monkey Island: da 6 a 15 immagini al secondo). La scelta si
ricorda per ogni gioco, in un file accanto allo Slave
(`SecretOfMonkeyIslandIt.ami68x`). Per i giochi che fanno lampeggiare lo
sfondo insieme al puntatore (in Monkey Island, come su un Amiga, i pixel
di un colore della stanza pulsano con il cursore) compare anche
**Colori: originali**, che passa a **Colori: fermi**. **Filtro** sceglie
come si vede l'immagine: *HD* (il predefinito: i contorni ricostruiti,
lisci alla risoluzione dello schermo), *ultra* (solo su Windows: contorni,
sfumature e luce ridisegnati dalla scheda grafica; dove non può, HD), *super*
(il dithering fuso, gli scalini dei pixel ammorbiditi ma non arrotondati, i
bordi netti), *CRT* (le righe e la morbidezza di un televisore), *nitido* (pixel netti), *liscio* (i bordi dei pixel arrotondati,
Scale2x) e *morbido* (sfumato); **Formato** sceglie quanto ne occupa lo
schermo: *pieno* (il predefinito: l'immagine del gioco su tutto lo
schermo, senza bordo né bande), *originale* (tutto il quadro, con il
bordo) e *zoom* (solo l'immagine del gioco, con le sue proporzioni). I due
pulsanti cambiano solo il gioco che stai giocando, e il filtro si ricorda
per quel gioco, come la CPU; la scelta di base di
tutti i giochi (*HD* e *pieno*, se non la cambi) sta nella finestra
delle impostazioni (`~/.ami68x/whdload.prefs`). Si sceglie nella
finestra, poi `F12` per lo schermo intero ([WHDLOAD.md](WHDLOAD.md), §28). A schermo intero la barra sparisce.

**Gli stati salvati.** Ogni gioco ha **sei slot**. **Salva stato** e
**Carica stato** mettono il gioco in pausa e aprono sotto il pulsante un
pannello con l'immagine, la data e l'ora di ogni stato. Si sceglie con il
mouse, con le frecce e `Invio`, con i tasti `1`-`6` o con il joypad; `Esc`
o un clic fuori chiude. In uno slot vuoto si salva subito; per sostituire
uno stato o per caricarne uno il pannello chiede conferma. A schermo intero,
o quando il gioco ha il mouse, si apre con `Maiusc+F12` (salva) e
`Maiusc+F11` (carica).

Quando un gioco che ha uno stato salvato riparte, ami68x chiede se
**riprendere dall'ultimo stato** o cominciare dall'inizio. Con la casella
«Fai sempre così per tutti i giochi» non lo chiede più; si cambia idea nella
finestra delle impostazioni («Stato salvato all'avvio») o, per un gioco
solo, con l'opzione `Resume=Ask`, `Resume=Yes` o `Resume=No`.

Lo stato (memoria, CPU, chip, CIA, copper, audio) va in un file accanto allo
Slave (`OscarAGA.state`, poi `OscarAGA.2.state` ... `OscarAGA.6.state`); un
gioco lanciato da un'immagine disco lo riporta sull'immagine alla fine. I
file che il gioco scrive da sé (punteggi, salvataggi) restano a parte. Uno
stato di un altro gioco o di un'altra versione di ami68x viene rifiutato, e
il gioco continua.

![I quattro filtri su Cannon Fodder CD32, a 1920 x 1080: nitido, CRT, liscio, morbido](docs/whd-filtri.png)

![Oscar AGA: super, liscio, nitido, morbido](docs/whd-super.png)

| Tasto | Cosa fa |
|---|---|
| `F12` o `Alt+Invio` | schermo intero (a 50 Hz, se il monitor lo permette) e ritorno alla finestra |
| `F11` | libera il mouse preso dal gioco, per arrivare ai pulsanti della barra; un clic nella finestra lo riprende |
| il tasto d'uscita dello Slave (`F10` se non ne dice uno; `Num *` per Another World) o chiudere la finestra | esce dal gioco; `QuitKey=` lo cambia |
| frecce, `Ctrl`, `Alt` destro | joystick, fuoco e secondo pulsante: su Windows sempre, altrove con l'opzione `JoyKeys`; `NoJoyKeys` li lascia alla tastiera |
| gamepad | joystick, o joypad CD32 a 7 tasti |
| mouse | il mouse Amiga sulla porta 0 |

**Opzioni**, come tooltype dell'icona o sulla riga di comando: `AGA` ed
`ECS` (la macchina; di solito la sceglie lo Slave o il suo nome), `NTSC` e
`PAL`, `FullScreen`, `Blend` (per i monitor a 60 Hz), `Turbo` o `Turbo=2`...`8`
(la CPU più veloce, già dall'avvio), `Turbo=Auto`, `NoTurbo`, `SteadyColors` (lo sfondo fermo), `Filter=HD|Ultra|Super|CRT|Sharp|Smooth|Soft`, `Fit=Stretch|Zoom|Frame`, `Resume=Ask|Yes|No` (lo stato salvato all'avvio), `JoyKeys` e
`NoJoyKeys`, `QuitKey=`, `Custom1=` ... `Custom5=`, `Data=` (una cartella o
un archivio LhA/Zip), `PreLoad`, `NoWriteCache`, `SavePath=`.

**Kickstart.** Gli Slave che chiedono il Kickstart (kickemu, come North &
South e Another World) usano la ROM dell'utente, da
`~/.ami68x/Kickstarts` (su Windows `%USERPROFILE%\.ami68x\Kickstarts`), da
una cartella indicata con `AMI68X_KICKSTARTS` o dalla `DEVS:Kickstarts` del
Workbench. Vanno bene il nome di WHDLoad (`kick34005.A500`) e quelli di
Amiga Forever (`amiga-os-130.rom`, anche cifrate con `rom.key`). ami68x non
contiene Kickstart e non ne scarica.

**Provati**: The Addams Family, Oscar AGA, North & South, Another World
(l'italiano chiede la ruota dei codici: lo Slave la toglie solo alle
versioni francese e inglese), Cannon Fodder CD32, The Secret of Monkey Island (italiano), le demo "Announce" dei Lemon, "Electrons at
Work" dei TEK, "Coma" dei Rebels, "Elysium" dei Sanity, "Captured Dreams"
dei TBL (AGA). La macchina: OCS, ECS e AGA (8 piani, 256 colori a 24 bit,
HAM8, sprite larghi, scan doubling), PAL e NTSC, modi a 31 kHz;
decompressori RNC, Imploder, TPWM, Crunch-Mania; `resload_Delta`;
`resload_Protect*`. Lo scorrimento è liscio: su un monitor a 50 o 100 Hz
l'emulazione segue la sincronia verticale, su un monitor a 60 Hz lo schermo
intero passa a 50 Hz. `AMI68X_WHDSTATS=1` stampa all'uscita velocità,
fotogrammi in ritardo e audio.

### I giochi del Workbench

| MiniArcanoid, WBsteroids e Workbench Army (Aminet), nelle finestre del Workbench |
|---|
| ![MiniArcanoid, WBsteroids, Workbench Army](docs/wb-giochi.png) |

Questi giochi non usano WHDLoad: girano in una finestra del Workbench ma
leggono da sé il mouse e il joystick sui CIA e aprono lowlevel.library.
ami68x li serve anche fuori dal modo WHDLoad (vedi "CIA, porte di gioco e
giochi del Workbench" più sotto).

## Finestre: Intuition su SDL

I programmi con interfaccia grafica aprono finestre native sul desktop, come
faceva Rosetta con il Toolbox del Mac. Queste immagini vengono da programmi
Amiga scritti con gli header ufficiali dell'NDK 3.2, compilati da vbcc (che
gira anch'esso sotto ami68x) ed eseguiti da ami68x:

| Finestra Workbench (`tests/vbcc/finestra.c`) | Schermo custom a 32 colori (`tests/vbcc/schermo.c`) |
|---|---|
| ![finestra](docs/finestra.png) | ![schermo](docs/schermo.png) |

| Menu con sottomenu e voci a spunta (`tests/vbcc/menu.c`) | Gadget GadTools (`tests/vbcc/gadtools.c`) |
|---|---|
| ![menu](docs/menu.png) | ![gadtools](docs/gadtools.png) |

| Requester ASL di file e di font (`tests/vbcc/asl.c`) |
|---|
| ![asl](docs/asl.png) |

| Font da disco con diskfont.library (`tests/vbcc/font.c`) | Finestre sovrapposte su uno schermo custom (`tests/vbcc/livelli.c`) |
|---|---|
| ![font](docs/font.png) | ![livelli](docs/livelli.png) |

| Finestra console `CON:` (`tests/vbcc/console.c`) | Schermo RTG a 24 bit con cybergraphics.library (`tests/vbcc/rtg.c`) |
|---|---|
| ![console](docs/console.png) | ![rtg](docs/rtg.png) |

| Immagini ILBM, PNG e GIF e un suono 8SVX con datatypes.library (`tests/vbcc/datatipi.c`) |
|---|
| ![datatypes](docs/datatypes.png) |

* **Finestre Workbench → finestre native.** Ogni finestra ha la propria
  superficie, la cornice e i gadget di sistema (chiusura, profondità,
  ridimensionamento) disegnati da ami68x. La finestra nativa non ha cornice
  dell'host: si vede solo la finestra Amiga, che si sposta trascinando la sua
  barra del titolo, si ridimensiona col gadget in basso a destra
  (`IDCMP_NEWSIZE`) e va sopra o sotto le altre col gadget di profondità.
  Con `AMI68X_HOSTFRAME=1` le finestre riprendono la cornice dell'host.
* **Menu a comparsa vicino al puntatore**: col pulsante destro, nella
  finestra dove si preme, compare una colonna coi titoli dei menu sotto il
  puntatore e le voci del titolo indicato si aprono accanto (come facevano le
  utility a menu pop-up del Workbench); un clic veloce lascia il menu aperto
  e il clic seguente sceglie. Sono finestre dell'host sempre in primo piano,
  quindi non vengono tagliate dai bordi della finestra e restano dentro la
  parte visibile del desktop. Con `-b` (o `AMI68X_MENUS=bar`) si torna alla
  barra dei menu sopra la barra del titolo della finestra. Le finestre aperte con
  `WA_NewLookMenus` (il Workbench) hanno i menu bianchi di AmigaOS 3; le altre
  (Ed, i programmi per 2.0) quelli scuri coi pennini `BlockPen`/`DetailPen`
  dello schermo, come su un Amiga.
* **MagicMenu**: mentre la commodity MagicMenu è in funzione (e abilitata:
  Exchange la può disattivare) i menu, disegnati sempre da ami68x, seguono le
  sue preferenze: a tendina, a comparsa o secondo dove sta il puntatore; tasto
  tenuto premuto o menu persistenti, ritardo di apertura; aspetto standard, 3D
  vecchio stile o multicolor coi suoi colori, cornici, ombra, separatori,
  frecce, centratura sull'ultima voce scelta, immagine di sfondo; tastiera
  (il suo tasto, Amiga destro + Alt destro, poi cursori, Invio, Esc). *Usa*,
  *Salva* e *Prova* di MagicMenuPrefs hanno effetto subito. La trasparenza e
  l'ombra sfumata ci sono sugli schermi a 15-32 bit, non sul Workbench. Per
  averlo a ogni avvio MagicMenu deve stare in `SYS:WBStartup`.
* **Schermi custom** (`OpenScreen`/`OpenScreenTagList`, fino a 256 colori,
  palette con `SetRGB4`/`LoadRGB4`/`SetRGB32`/`LoadRGB32`): ogni schermo è una
  finestra nativa e le sue finestre (anche backdrop/borderless) ci vengono
  disegnate dentro.
* **IDCMP**: mouse (pulsanti, movimento con `REPORTMOUSE`), tasti
  (`VANILLAKEY`, `RAWKEY` con i codici raw Amiga e i qualificatori), gadget,
  `INTUITICKS`, attivazione/disattivazione, ridimensionamento. I messaggi
  arrivano sulla `UserPort` della finestra come su un vero Amiga, e `Wait()`,
  `WaitPort()`, `GetMsg()`, `Delay()` e `WaitTOF()` fanno girare il ciclo degli
  eventi dell'host.
* **graphics.library**: `Move`/`Draw`/`PolyDraw`, `RectFill`, `WritePixel`/
  `ReadPixel`, `Text` (JAM1/JAM2/COMPLEMENT/INVERSVID, grassetto e
  sottolineato), `DrawEllipse`, aree piene (`AreaMove`/`AreaDraw`/
  `AreaEllipse`/`AreaEnd`), `ScrollRaster`, `SetRast`, BitMap planari
  (`AllocBitMap`, `InitBitMap`, disegno off-screen) e blit (`BltBitMap`,
  `BltBitMapRastPort`, `ClipBlit` con minterm), `WritePixelArray8`, pen e
  palette, `WaitTOF` a 50 Hz.
* **Menu**: con il tasto destro premuto compaiono i menu (a comparsa, o la
  barra con `-b`), la tendina e i sottomenu; al rilascio arriva `IDCMP_MENUPICK` con il numero
  standard menu/voce/sottovoce (o `MENUNULL`). Voci a spunta (`CHECKIT`,
  `MENUTOGGLE`, `MutualExclude`), voci e menu disabilitati, separatori,
  scorciatoie Amiga destro + tasto (`COMMSEQ`; sull'host il tasto Win/Cmd o
  AltGr), `ItemAddress`, `OnMenu`/`OffMenu`. Le strutture `Menu`/`MenuItem`
  scritte a mano e i menu GadTools (`CreateMenusA`, `LayoutMenusA`,
  `FreeMenus`, `GT_GetIMsg`...) funzionano allo stesso modo.
* **Gadget GadTools**: `CreateContext`, `CreateGadgetA`, `FreeGadgets`,
  `GT_SetGadgetAttrsA`/`GT_GetGadgetAttrsA`, `GT_RefreshWindow`,
  `DrawBevelBoxA`, `GT_FilterIMsg` e tutti i tipi: `BUTTON`, `CHECKBOX`,
  `CYCLE`, `MX`, `STRING`, `INTEGER`, `SLIDER` (con livello formattato),
  `SCROLLER` (con frecce), `LISTVIEW` (scorrimento, selezione, `ShowSelected`),
  `PALETTE`, `TEXT`, `NUMBER`. Etichette con `PLACETEXT_*` e la sottolineatura
  `_`, gadget disabilitati in grigio retinato, `IDCMP_GADGETUP`/`GADGETDOWN`/
  `MOUSEMOVE` con il `Code` che GadTools mette (stato, voce, livello); Tab passa
  al campo di testo successivo.
* **Multitasking**: ogni task exec gira in una coroutine dell'host con il
  proprio stack C e il proprio stato della CPU 68k; lo scheduler cambia task
  in `Wait`, `Delay`, nell'I/O del timer e ogni 20 ms all'ingresso delle
  funzioni di libreria (non sotto `Forbid`). Funzionano `AddTask`/`RemTask`
  (e quindi `CreateTask` di amiga.lib), `Signal`/`Wait` e i messaggi tra
  task, `FindTask` per nome, `CreateNewProc` (tutti i tag `NP_` principali,
  `NP_ExitCode`, `Exit()` nel figlio) e `CreateProc`, `SystemTagList` con
  `SYS_Asynch` e il comando `Run` della mini-shell. timer.device è
  asincrono: `SendIO` risponde alla scadenza, con `CheckIO`, `WaitIO` e
  `AbortIO`. Prova: `tests/vbcc/processi.c`.
* **Librerie e device 68k da disco**: se `OpenLibrary` chiede una libreria
  che ami68x non implementa in C, la carica da `LIBS:` (poi `PROGDIR:libs/`,
  `PROGDIR:` e `libs/` nella directory corrente) come fa ramlib: `LoadSeg`,
  ricerca della RomTag, `InitResident` (con `RTF_AUTOINIT`: `MakeLibrary`,
  `InitStruct`, vettori assoluti o relativi, routine di init) e poi la sua
  `Open()`. Il codice della libreria viene tradotto come quello del programma.
  Lo stesso vale per `OpenDevice` con `DEVS:`, `DoIO`/`SendIO`/`CloseDevice`,
  purché il device completi le richieste senza un proprio task. Prove:
  `tests/vbcc/provalib.s` e `provadev.s`, scritti in assembler 68k e
  assemblati con vasm sotto ami68x.
* **BOOPSI**: `MakeClass`/`AddClass`/`FreeClass`, `NewObjectA`,
  `DisposeObject`, `SetAttrsA`, `GetAttr`, `SetGadgetAttrsA`,
  `DoGadgetMethodA`, `NextObject`, `ObtainGIRPort`, `PointInImage`. Classi e
  oggetti hanno in memoria le strutture vere (`IClass`, `_Object`), quindi il
  codice 68k può creare sottoclassi con un proprio dispatcher e usare
  `DoMethod`/`DoSuperMethod` di amiga.lib. Le classi di sistema sono scritte
  in C: `rootclass`, `imageclass`, `frameiclass`, `sysiclass`,
  `fillrectclass`, `itexticlass`, `gadgetclass`, `buttongclass`,
  `frbuttonclass`, `propgclass`, `strgclass`, `groupgclass`, `icclass`,
  `modelclass`, con
  le notifiche `ICA_TARGET`/`ICA_MAP` e `IDCMP_IDCMPUPDATE`. I gadget custom
  nelle finestre ricevono `GM_RENDER`, `GM_HITTEST`, `GM_GOACTIVE`,
  `GM_HANDLEINPUT` (mouse, tasti ed eventi timer finché sono attivi, con
  `GMR_REUSE`) e `GM_GOINACTIVE`; `DrawImage`/`DrawImageState` disegnano
  anche le immagini BOOPSI. Prova: `tests/vbcc/boopsi.c`.
* **Finestre console**: `CON:` e `RAW:` aprono una vera finestra
  (`CON:x/y/larghezza/altezza/titolo/opzioni`, con `CLOSE`, `WAIT`, `NOSIZE`)
  che capisce i codici di controllo della console Amiga: CR, LF, BS, TAB, FF,
  i movimenti del cursore e le cancellazioni CSI, colori e stili SGR
  (grassetto, corsivo, sottolineato, inverso, penne 0-7), la richiesta di stato
  della finestra (`CSI 0 q`) e della posizione del cursore (`CSI 6 n`). In
  `CON:` la riga si scrive e si corregge nella finestra e arriva al programma
  con Return; in `RAW:` o dopo `SetMode(fh, 1)` arrivano i singoli tasti, le
  frecce e i tasti funzione come sequenze CSI. Ctrl-C manda il segnale di
  interruzione, Ctrl-\ e il gadget di chiusura danno fine file; funziona
  anche `WaitForChar`. Con `AMI68X_CONSOLE=terminal` (o senza display) `CON:`
  resta il terminale. Prova: `tests/vbcc/console.c`.
* **console.device su una finestra del programma** (unità 0, 1 e 3 con
  `io_Data` = la finestra, come fanno MEmacs ed Ed): c'è la `ConUnit` con
  cursore e misure, `CMD_WRITE`, `CMD_READ` (anche asincrono con `SendIO` e
  `AbortIO`), `CMD_CLEAR` e la keymap con `CD_ASKKEYMAP`. In modalità raw un
  tasto che scrive un carattere arriva una volta sola (dall'host vengono sia
  il tasto sia il testo).
* **console.device come libreria** (`OpenDevice` con unità `CONU_LIBRARY`):
  `RawKeyConvert` con keymap USA (Shift, Caps Lock, Ctrl, sequenze CSI per
  frecce, tasti funzione e Help) e `CDInputHandler`; `layers.library` (le
  finestre sono superfici dell'host, quindi lock e clip non servono) e
  `locale.library` con le funzioni di classificazione dei caratteri.
* **Schermi custom a livelli**: ogni finestra di uno schermo custom disegna
  in un proprio backing store e lo schermo visibile viene ricomposto dal suo
  livello di fondo (barra del titolo, RastPort dello schermo) più le finestre
  in ordine di profondità, come con finestre smart refresh: il contenuto
  coperto non si perde. Le finestre si trascinano dalla barra del titolo, si
  ridimensionano con il gadget apposito e cambiano profondità con il gadget di
  profondità o con `WindowToFront`/`WindowToBack`/`MoveWindowInFrontOf`;
  `MoveWindow`, `SizeWindow` e `ChangeWindowBox` funzionano anche qui.
* **Grafica RTG (cybergraphics.library)**: uno schermo aperto con
  `SA_Depth` oltre 8 (15, 16, 24, 32) o con un modo RTG è truecolor: ogni
  pixel ha il suo colore a 24 bit, le penne passano dalla palette al momento
  del disegno (cambiare la palette dopo non ricolora quanto già disegnato,
  come su una scheda grafica vera) e la finestra nativa mostra direttamente
  i colori. Ci sono 16 modi (da 320×240 a 1024×768, a 8, 16, 24 e 32 bit) per
  `BestCModeIDTagList`, `AllocCModeListTagList`, `IsCyberModeID`,
  `GetCyberIDAttr` e `GetVPModeID`; `WritePixelArray`/`ReadPixelArray`
  (RGB, RGBA, ARGB, LUT8, GREY8, RAW), `WriteLUTPixelArray`,
  `ScalePixelArray`, `WritePixelArrayAlpha`, `BltTemplateAlpha`,
  `ReadRGBPixel`/`WriteRGBPixel`, `FillPixelArray`, `InvertPixelArray`,
  `MovePixelArray`, `DoCDrawMethodTagList`, `GetCyberMapAttr`.
  `AllocBitMap` più profonda di 8 bit (o amica di una bitmap truecolor)
  crea una bitmap chunky ARGB32 in memoria guest: `LockBitMapTagList` ne dà
  l'indirizzo e il programma ci scrive direttamente; i blit tra bitmap RTG,
  finestre e bitmap planari convertono i colori. Bloccare la `BitMap` dello
  schermo dà una copia di ciò che si vede, e `UnLockBitMap` riporta i pixel
  cambiati nel livello (finestra o fondo) che li mostra. `CModeRequestTagList`
  non apre un requester: sceglie il primo modo adatto o quello indicato da
  `AMI68X_CGX_MODE` (es. `800x600x24`). Le bitmap RTG sono sempre ARGB32,
  anche nei modi a 15/16 bit.
* **Suono**: un mixer sull'host (SDL, 16 bit stereo, ricampionamento
  lineare) suona tutto ciò che segue, insieme.
  * `audio.device`: i quattro canali di Paula (0 e 3 a sinistra, 1 e 2 a
    destra) con periodo e volume veri. Allocazione dei canali (anche
    all'`OpenDevice` e con precedenza), `CMD_WRITE` con cicli (anche
    infiniti), `ADIOF_PERVOL`, `ADIOF_WRITEMESSAGE`, `ADCMD_PERVOL`,
    `ADCMD_FINISH`, `ADCMD_WAITCYCLE`, `CMD_STOP`/`CMD_START`/`CMD_FLUSH`/
    `CMD_RESET`, `ADCMD_FREE`, `AbortIO`. Le richieste si completano quando il
    suono è davvero finito: `DoIO` aspetta, `SendIO`/`BeginIO` rispondono
    sulla porta.
  * `ahi.device` come device (`CMD_WRITE` a 8/16/32 bit mono e stereo,
    frequenza, volume, posizione, `ahir_Link` per il doppio buffer senza
    buchi) e come libreria: `AHI_AllocAudioA` con canali, suoni, hook del
    suono e del player, `AHI_LoadSound`, `AHI_SetSound`/`SetFreq`/`SetVol`
    immediati o al giro successivo, `AHI_PlayA`, `AHI_ControlAudioA`,
    `AHI_GetAudioAttrsA`, `AHI_BestAudioIDA`, il requester del modo audio.
    Gli hook girano nel task del programma quando questo chiama il sistema
    (su un Amiga vero girano in interrupt).
  * La scheda audio: il driver che SDL sceglie (WASAPI su Windows),
    altrimenti gli altri a turno (DirectSound, winmm); senza console il log
    (`ami68x.log`, `whdload.log`) dice quale suona, o perché nessuno.
  * Senza scheda audio il mixer va a tempo reale su un suo thread;
    `AMI68X_AUDIO_WAV=file.wav` salva l'uscita (così la verificano i test),
    `AMI68X_AUDIO=none` la scarta.
* **Pacchetti DOS**: `DoPkt`, `SendPkt`, `WaitPkt`, `ReplyPkt`, e un
  `PutMsg` di un pacchetto alla porta del filesystem (`fh_Type`) come fa
  asyncio.library: `ACTION_READ`, `ACTION_WRITE`, `ACTION_SEEK`,
  `ACTION_END`, `ACTION_FLUSH`, `ACTION_IS_FILESYSTEM`.
* **iffparse.library** nativa: lettura con `ParseIFF` in modalità SCAN e
  STEP, `PropChunk`, `StopChunk`, `CollectionChunk`, `StopOnExit`,
  `FindProp`, `FindCollection`, `CurrentChunk`, `ParentChunk`,
  `ReadChunkBytes`/`Records`; scrittura con `PushChunk` (anche a dimensione
  ignota, corretta alla chiusura), `WriteChunkBytes`, `PopChunk`; stream DOS
  (`InitIFFasDOS`) o hook del programma (`InitIFF`); local item. Niente
  clipboard.
* **datatypes.library**: `picture.datatype`, `sound.datatype` e
  `text.datatype` sono sottoclassi BOOPSI di `datatypesclass` (che è un
  gadget), con una sottoclasse per formato: ILBM (ByteRun1, EHB, HAM6/HAM8,
  ILBM profondi a 24 bit), PNG (con libpng), GIF, BMP; 8SVX (anche delta di
  Fibonacci) e WAV; `ascii.datatype` per i file di testo (`TDTA_Buffer`,
  righe e colonne come unità di scorrimento, `DTA_Title`) e
  `amigaguide.datatype` per i documenti AmigaGuide (vedi sotto). I file sono
  decodificati sull'host. `NewDTObjectA` (da file, da
  memoria o vuoto), `GetDTAttrsA`/`SetDTAttrsA` (`PDTA_BitMapHeader`,
  `PDTA_ColorRegisters`, `PDTA_CRegs`, `PDTA_NumColors`, `PDTA_BitMap`,
  `PDTA_DestBitMap` per lo schermo dopo `DTM_PROCLAYOUT`, `SDTA_Sample`,
  `SDTA_Period`, `SDTA_VoiceHeader`...), `AddDTObject` e
  `RefreshDTObjects` (l'immagine si disegna nella finestra, scorrevole con
  `DTA_TopVert`/`TopHoriz`; un suono mostra la forma d'onda e suona col
  clic), `DTM_TRIGGER` con `STM_PLAY`/`STM_STOP` e segnale di fine,
  `DTM_DRAW`, `PDTM_READPIXELARRAY`/`WRITEPIXELARRAY`, `ObtainDataTypeA`,
  `GetDTMethods`, `GetDTTriggerMethods`, `GetDTString`. Sugli schermi a
  palette i colori vanno alla penna più vicina; sugli schermi RTG restano
  a 24 bit.
* **Regioni e ritaglio**: `NewRegion`, `OrRectRegion`, `AndRectRegion`,
  `XorRectRegion`, `ClearRectRegion`, le operazioni tra regioni, e
  `InstallClipRegion` di layers.library con ritaglio vero di tutto il disegno.
* **Gadget proporzionali classici** (`PROPGADGET` con `PropInfo`, knob
  automatico o immagine, `ModifyProp`/`NewModifyProp`).
* **Workbench e icone**: `ami68x -w programma [file...]` avvia il programma
  come con un doppio clic sull'icona (nessuna CLI, messaggio `WBStartup` sulla
  porta del processo con una `WBArg` per il programma e una per ogni file,
  stack preso dall'icona). icon.library legge e scrive i veri file `.info`
  (immagini, default tool, tooltype, dati del cassetto): `GetDiskObject`,
  `GetDiskObjectNew` (icona predefinita del tipo giusto se manca),
  `PutDiskObject`, `DeleteDiskObject`, `GetDefDiskObject`, `FindToolType`,
  `MatchToolValue`. `tools/gen_icon.py` crea file `.info` per le prove
  (con `--glow` o `--newicon` anche a colori).
* **Requester ASL** (`AllocAslRequest`, `AslRequest`, `FreeAslRequest` e
  le vecchie `AllocFileRequest`/`RequestFile`): sono vere finestre Intuition
  costruite con i gadget GadTools, ridimensionabili.
  * *File*: elenco con cassetti prima e dimensioni, ingresso nei cassetti con
    un clic, Parent, Volumes (volumi e assign), campi Pattern/Drawer/File,
    doppio clic o Return per confermare. Gestisce `DoPatterns`,
    `DoMultiSelect` (Shift+clic, risultato in `fr_ArgList` con un lock per
    file), `DoSaveMode`, `DrawersOnly`, `RejectIcons`, `AcceptPattern`/
    `RejectPattern`, `FilterDrawers` e i valori iniziali; cassetto e file
    restano memorizzati tra una chiamata e l'altra.
  * *Font*: elenco dei font (topaz più quelli in `FONTS:` se è assegnato) e
    delle dimensioni, campo dimensione, anteprima; stile, modo di disegno e
    penne testo/sfondo se richiesti.
  * *Modo schermo*: modi PAL/NTSC LowRes/HighRes/SuperHighRes (anche
    interlacciati), larghezza, altezza, profondità, overscan e AutoScroll.
* **Intuition**: gadget booleani (anche TOGGLESELECT) e di testo
  (`STRGADGET` con modifica), `IntuiText`, `Border`, `Image` planari,
  `EasyRequest`/`AutoRequest` come message box native, `DrawInfo`, schermo
  pubblico Workbench.
* **Font**: graphics.library disegna con il `TextFont` della RastPort,
  qualunque esso sia: font fissi e proporzionali (`tf_CharLoc`,
  `tf_CharSpace`, `tf_CharKern`), stili algoritmici (grassetto, corsivo,
  sottolineato), JAM1/JAM2/COMPLEMENT/INVERSVID; `TextLength`,
  `TextExtent`, `TextFit`, `OpenFont`, `AddFont`/`RemFont` e `AskFont`
  lavorano sulle metriche vere. diskfont.library carica i font bitmap Amiga
  da `FONTS:` (file `.font` con le dimensioni e un file hunk per dimensione,
  la più vicina se quella chiesta non c'è) e fornisce `AvailFonts`. Il font
  predefinito è un 8×8 con le stesse metriche di Topaz 8 (il font "Clean" di
  Dale Schumacher, licenza libera; Topaz sta nella ROM Kickstart e non è
  usato), con le lettere accentate Latin-1. `tools/gen_amigafont.py`
  converte i font bitmap X11 in font Amiga, anche in versione
  proporzionale, per provare tutto questo senza font protetti.

Opzioni: `-z N` sceglie la scala (pixel host per pixel Amiga, default 2).
Per i test senza display: `SDL_VIDEODRIVER=dummy`, `AMI68X_EVENTS` (eventi
scriptati, es. `"300:click:40:30;600:key:a;900:close"`), `AMI68X_SNAPDIR`
(salva le finestre in BMP; anche con l'evento `snap:nome`; `sclick` è un clic
con Shift; `lost` è il rilascio del tasto sinistro andato alla finestra di
un altro programma), `AMI68X_REQUEST` (risposta automatica ai requester).
`tests/run_gui.sh` compila e prova i programmi di esempio.

Se non si può aprire nessuna finestra (ami68x compilato senza SDL2), i
requester ASL prendono la risposta da `AMI68X_ASL_FILE` (es.
`"Work:testi/lettera.txt"`), `AMI68X_ASL_FONT` (`"topaz.font/8"`) e
`AMI68X_ASL_MODE` (ID esadecimale, es. `00029004`); senza variabile valgono
come Annulla.

Senza SDL2 al momento della compilazione ami68x funziona comunque: i
programmi da riga di comando girano e `OpenWindow()` fallisce in modo pulito.

## Programmi veri da Aminet

Oltre a LhA e vbcc, girano senza modifiche questi binari originali:

* **Play16 1.9** (`mus/play/Play16_v1.9`), lettore di WAV, 8SVX, AIFF... con
  uscita AHI: usa l'API di basso livello di AHI con quattro buffer dinamici,
  l'hook del suono che sveglia il task, e `asyncio.library` (caricata da
  `LIBS:`) che legge i file con pacchetti DOS mandati al filesystem.
* **DTview 1.3** (`gfx/show/DTview1.3`): carica le immagini con
  `NewDTObject`, apre uno schermo della profondità giusta (anche a 24 bit,
  RTG) e ci copia la bitmap.
* **ShowDT 2.4** (`gfx/show/ShowDT24`, versione con requester): chiede la
  misura con `DTM_FRAMEBOX`, apre uno schermo e una finestra backdrop con
  `WA_SuperBitMap` che mostra direttamente la bitmap dell'immagine.

| Play16 con AHI (in verde, il suono catturato) | DTview e ShowDT: ILBM a 256 colori e PNG a 24 bit (stessa schermata con entrambi) |
|---|---|
| ![play16](docs/play16.png) | ![dtview](docs/dtview.png) |

### MUI 3.8

La vera `muimaster.library` 3.8 di Aminet (`util/libs/mui38usr`) gira
senza modifiche, con le sue classi esterne (`MUI:Libs/mui/*.mui`, `.mcc`).
Tutte e 18 le demo dell'archivio che non chiedono pezzi di AmigaOS assenti
si aprono, si disegnano e rispondono: MUI-Demo (con la finestra Listviews:
directory e volumi), ShowHide, Pages, Slidorama, Layout, Popup, Balancing,
Virtual, Menus, DragnDrop, Class1-3, EnvBrowser, Subtask, InputHandler,
AppWindow e BoopsiDoor (una `colorwheel.gadget` dentro MUI: cliccando la
ruota si muovono gli indicatori di tinta e saturazione). WbMan esce perché
cerca `SYS:WBStartup`.

```sh
M=tests/aminet/mui38usr/MUI
ami68x -A MUI=$M -A LIBS=$M/Libs -A ENV=/tmp/env $M/Demos/MUI-Demo
```

![mui](docs/mui.png)

Per MUI sono serviti: `keymap.library` (con una vera struct KeyMap USA),
`commodities.library` (oggetti senza hotkey; Exchange elenca e comanda le commodity), le librerie da `LIBS:` con
sottocartella (`mui/Gauge.mui`), il database dei modi video
(`GetDisplayInfoData`, `FindDisplayInfo`, `NextDisplayInfo`,
`BestModeIDA`), `WhichLayer`, il primo `IDCMP_REFRESHWINDOW` dopo
l'apertura, i tag `WA_SizeBRight`/`WA_SizeBBottom` (con il gadget di
ridimensionamento nel bordo sbagliato MUI trovava l'area interna più
stretta del previsto e non disegnava), la `StringExtend` dei gadget
stringa BOOPSI (MUI ci scrive i colori: senza, scriveva su ExecBase),
`BltMaskBitMapRastPort`, `AllocRemember`, la DosList (`LockDosList`,
`NextDosEntry`, `FindDosEntry`) e le AppWindow di workbench.library. Le
tabelle di salto di commodities, rexxsyslib, lowlevel e amigaguide vengono
dai file `.sfd` dell'NDK 3.2 (`tools/gen_lvo.py` ora legge anche quelli).

### ReqTools

La vera `reqtools.library` 2.x di Aminet (`util/libs/ReqToolsUsr`) e la sua
demo girano senza modifiche: requester di messaggio con lo sfondo a trama,
stringa, numero, file (anche a selezione multipla e di cassetti), font,
palette (con la ruota dei colori, se la si sceglie nel suo editor delle
preferenze, che gira anch'esso), volumi e modi video.

```sh
R=tests/aminet/reqtools/ReqTools
cd $R/Demo && ami68x -A LIBS=$R/libs ./demo
```

![reqtools](docs/reqtools.png)

Per reqtools sono serviti: `VideoControl` con la ViewPortExtra (da lì prende
l'area visibile e quindi la misura dei requester), il riempimento con
pattern di `RectFill` (`SetAfPt`) e di `fillrectclass` (`IA_APattern`,
`IA_Mode`), la catena `NextImage` seguita anche dopo le immagini BOOPSI,
l'ordine di disegno di Intuition (i gadget GadTools, marcati
`GTYP_GADTOOLS`, dopo gli altri e dall'ultimo al primo: così lo sfondo,
creato per ultimo, finisce sotto i pulsanti), il grassetto che non allarga
il passo dei caratteri, `ParsePattern` che copia tali e quali i pattern
senza caratteri jolly (un pattern vuoto vuol dire "nessun filtro"),
`ViewPort.RasInfo` (da cui il palette requester legge la profondità),
`InitRequester` e le variabili d'ambiente binarie (`GetVar` con
`GVF_BINARY_VAR`: le preferenze di ReqTools).

### colorwheel.gadget e gradientslider.gadget

Le due classi BOOPSI di AmigaOS 3.x che usano gli editor di palette sono
native: pubbliche con i loro nomi e apribili come librerie
(`gadgets/colorwheel.gadget`, con `cl_Class` nella ClassLibrary e
`ConvertHSBToRGB`/`ConvertRGBToHSB`). La ruota si disegna in RGB (con
dithering ordinato sugli schermi a pochi colori), segue il mouse,
notifica `WHEEL_Hue`, `WHEEL_Saturation` e i tre canali RGB, e prende la
luminosità dal gradientslider collegato con `WHEEL_GradientSlider`; il
cursore sfuma tra le penne di `GRAD_PenArray`, orizzontale o verticale.
`AMI68X_WATCH=indirizzo` segnala il blocco che cambia un long in memoria:
così si è trovata la scrittura su ExecBase.

Per far funzionare Play16, DTview e ShowDT sono serviti: i pacchetti DOS, `QueryOverscan`, gli
schermi `SA_BitMap`, le finestre `WA_SuperBitMap`, `DTM_FRAMEBOX`, una
palette per le immagini truecolor (come in modalità V42), i tag stringa di
AHI (`AHI_TagBaseR`) e lo spazio Zorro II ($200000-$9FFFFF) leggibile come
memoria a zero. All'uscita il codice di SAS/C rilegge una lista che sta in
uno stack ormai sovrascritto: su un Amiga vero, senza MMU, quella lettura
passa senza danni, e ora anche qui.

### Personal Paint 7.1

Personal Paint 7.1c di Cloanto (che ne permette l'uso privato e non
commerciale, ma non la ridistribuzione: non è nel repository) gira senza
modifiche: si disegna a mano libera, con linee, cerchi e rettangoli nei
colori della tavolozza, i menu si aprono portando il puntatore sulla riga
più alta dello schermo e premendo il tasto destro, come su un Amiga vero, e
il requester di salvataggio scrive un IFF ILBM corretto (ByteRun1, 640×512 a
8 colori, letto e ridisegnato fuori da ami68x identico). Carica anche le
immagini, riaprendo lo schermo nel formato giusto (`Clown.pic`, 320×200 a
256 colori). Per arrivarci sono servite:

* la lista `MemList` di ExecBase, con un `MemHeader` per la memoria chip e
  uno per la fast, e `mh_Free` sempre aggiornato: Personal Paint la legge
  per decidere quanta memoria usare (senza, apriva in "Memory save mode");
* le risorse di exec (`AddResource`, `OpenResource`, `RemResource`) e una
  `draco.resource`: il DraCo è l'Amiga compatibile senza chip custom, come
  ami68x, e le librerie di blitting di Personal Paint che la trovano fanno
  tutto con la CPU e graphics.library invece di programmare il blitter a
  `$DFF000`;
* i layer creati dal programma su una BitMap qualsiasi
  (`CreateUpfrontLayer`, `CreateBehindLayer`, le versioni con hook,
  `DeleteLayer`, `MoveLayer`, `SizeLayer`, `UpfrontLayer`...), che Personal
  Paint usa per disegnare nell'immagine; `BltTemplate`, `ExtendFont` e
  `StripFont`, `GetPrefs` e `SetMouseQueue`;
* `BltBitMap` dentro e fuori dalla BitMap di uno schermo vede lo schermo
  come si mostra: quello che il programma copia nella BitMap finisce anche
  nelle finestre che la coprono, e quello che ne legge viene dalle finestre
  (Personal Paint copia lì l'immagine e calcola così l'evidenziazione delle
  liste), mentre lo strato dello schermo sotto le finestre resta com'era;
* i tasti vanno alla finestra attiva, non a quella sotto il puntatore, anche
  sugli schermi dei programmi; e `DrawEllipse` con raggio zero disegna un
  punto invece di non finire più.

Il test `pittura` (vbcc, in `tests/run_gui.sh`) verifica tutte queste cose
con un programma scritto apposta.

Per indagare su programmi che si fermano: `-t` traccia le chiamate al
sistema; con `AMI68X_PCTRACE=1` la Guru Meditation elenca gli ultimi 64
blocchi eseguiti (tutti con `-i`) e il codice attorno al punto del crash;
`AMI68X_DUMP=indirizzo,lunghezza` (esadecimali) aggiunge una zona di
memoria; `AMI68X_STRICTMEM=1` lascia non mappato lo spazio Zorro II.

## Handler AmigaDOS caricati da disco

File e directory dell'host li serve ami68x stesso, ma un device può avere
il suo handler Amiga vero, come su AmigaOS:

```sh
ami68x -M NOP=Devs/DOSDrivers/NOP programma          # una voce DOSDrivers
ami68x -M MEM=Devs/MountList programma               # la voce MEM: di una MountList
ami68x -M MEMO=L/memoria programma                   # l'handler stesso
```

oppure dalla shell (`SystemTags("Mount MEM2: FROM DEVS:DOSDrivers/MEM2")`) o
con `MakeDosEntry`/`AddDosEntry`. Il device entra nella DosList con il suo
DeviceNode; al primo accesso l'handler (`Handler =`, cercato anche accanto al
file di mount) viene caricato con `LoadSeg`, avviato come processo con lo
stack e la priorità del mount e riceve il pacchetto di avvio (nome,
`dn_Startup`, DeviceNode), come fa AmigaDOS per gli handler in C
(`GlobVec = -1`). Da lì in poi `Open`, `Read`, `Write`, `Seek`, `Lock`,
`Examine`/`ExNext`/`ExAll`, `CreateDir`, `DeleteFile`, `Rename`, `Info`,
`NameFromLock`, `SetProtection`, `SetComment`, `OpenFromLock`... sui nomi
di quel device, sui volumi che l'handler aggiunge alla DosList e sui file e
lock che ha dato diventano pacchetti mandati alla sua porta: il chiamante
aspetta la risposta mentre gli altri task (l'handler compreso) girano.
Funzionano anche i percorsi relativi a una sua directory corrente, gli
assign verso suoi lock, `DoPkt`/`DeviceProc`/`GetDeviceProc` e i nomi dei
`FileInfoBlock` passati da BSTR a stringhe C come fa dos.library.

Provati con `tests/vbcc/memoria.c` (un disco in memoria scritto in C per il
test, con file, cartelle e un volume suo) e con due handler veri di Aminet:
**NOP-Handler** (`util/misc/NOP-Handler`, stream di lunghezza a richiesta) e
**Random-Handler** (`util/cli/random-handler`, tredici generatori di numeri
casuali; apre `input.device`, che ora c'è). Non sono supportati i
filesystem Amiga caricati da un mount (`FileSystem =` con `Device =`) né gli
handler BCPL: le immagini di disco le legge il filesystem di ami68x (sotto).

## Immagini di dischetto e di hard disk (ADF/HDF)

Un file `.adf` o `.hdf` dato a `-M` diventa un disco Amiga:

```sh
ami68x -M DF0=disco.adf DF0:c/programma            # un programma preso dal dischetto
ami68x -M DF0=giochi.adf -M DH0=lavoro.hdf programma
tools/mkadf.py disco.adf -n Prova --ofs src=Sorgenti leggimi   # creare un'immagine
```

Il filesystem è scritto da zero in `src/adffs.inc` e gira come handler del
device: un processo che riceve i pacchetti DOS come un handler vero, quindi
tutto quello che vale per gli handler (sopra) vale anche qui, e il volume
(`Prova:`, il nome del disco) compare nella DosList. Legge e scrive
**OFS e FFS**, con o senza nomi internazionali (`DOS\0`..`DOS\3`); i dischi
DirCache (`DOS\4`, `DOS\5`) solo in lettura. Un'immagine fino a 64 MB viene
caricata tutta in memoria all'apertura, così aprire cassetti e leggere icone
non aspetta il disco dell'host (né l'antivirus, su Windows); le scritture
vanno sia nella copia in memoria sia subito nel file immagine, con checksum, blocchi di estensione, catene di hash ordinate
e bitmap aggiornati: le immagini restano integre per `xdftool fsck` e per
WinUAE. Un disco con la bitmap non valida viene rivalidato all'avvio. Gli
HDF possono essere partizioni nude (anche con la geometria a cilindri di
WinUAE/xdftool) o dischi con **RDB**: si monta la partizione col nome del
device, altrimenti la prima.

Dal disco si possono anche avviare programmi: `ami68x -M DF0=x.adf DF0:c/prog`
carica `prog` dall'immagine, con `PROGDIR:` sul disco; `LoadSeg`, i comandi
della shell (anche da `C:` assegnato al disco), `OpenLibrary`/`OpenDevice`
da `LIBS:`/`DEVS:`, i font, le icone (`GetDiskObject`/`PutDiskObject`), i
datatypes e il requester ASL leggono i file attraverso l'handler.

Avviato così da un disco, ami68x mette nei drive anche le altre immagini che
trova nella cartella corrente (che è `Work:`), come dischetti inseriti: gli
ADF in `DF0:`..`DF9:` (il primo libero), gli HDF in `DH0:`..`DH9:`, in ordine
alfabetico. Restano fuori le immagini già montate con `-M`, quelle che non
sono dischi AmigaDOS (i giochi con un formato loro) e un secondo disco con lo
stesso nome di uno già nel drive; `-n` non ne monta nessuna. Il loro handler
parte la prima volta che un programma guarda i volumi (`LockDosList`), così
il Workbench le trova come dischi inseriti e ne mostra l'icona. `ErrorReport`
("inserisci il volume...") risponde Annulla: nessun disco arriverà.

Provato con `tests/vbcc/disco.c` (file lunghi a pezzi, `SetFileSize`,
cartelle, rinomina, protezioni, commenti, cento file nella stessa cartella,
disco pieno con `ERROR_DISK_FULL`) su OFS e FFS, e con `tests/vbcc/sudisco.c`
avviato dal dischetto; le immagini usate dopo i test passano `xdftool fsck`.
I comandi di AmigaOS 3.1 presi da un dischetto Workbench vero girano
così: `Dir` (anche `ALL`), `List`, `Copy ... ALL`, `Delete ... ALL`,
`MakeDir`, `Rename`, `Protect`, `Filenote`, `Search` (anche `PATTERN`),
`Sort`, `Join`, `Type`, `Info`, `Avail`, `Version`, `Which`, `Eval`, `Date`,
`Assign`. Per loro `MatchFirst`/`MatchNext` entrano nelle cartelle
(`APF_DODIR`/`APF_DIDDIR`), `MatchPattern` accetta i pattern già compilati
(`P_ANY`...) che Search costruisce a mano, e c'è la lista dei residenti
(`AddSegment`/`FindSegment`/`RemSegment` e il comando interno `Resident`).
Con `-A C=DF0:C` un assign può puntare a una cartella di un disco montato.

### Il Workbench vero

La `workbench.library` di AmigaOS 3.1 sta nella ROM, ma Cloanto, che ne ha i
diritti, offre gratis la 40.5 da tenere su disco
([amigaforever.com/classic/download](https://www.amigaforever.com/classic/download/)).
Una copia è in `libs/` (vedi `libs/LEGGIMI.txt`: i diritti restano di Cloanto),
e `tools/get-wblib.sh` la riscarica dal loro sito in `~/.ami68x/libs`. Con
`-L workbench.library` ami68x usa quella da disco invece della sua, e `LoadWB`
dal dischetto Workbench apre il Workbench vero:

```
$ ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB
```

Ogni finestra del Workbench è una finestra nativa: la finestra di sfondo con le
icone dei volumi (SYS: con un disco fisso, RAM: con un chip di memoria, il
dischetto con la sua `Disk.info`), i cassetti con le icone vere del dischetto
("Workbench3.1 97% full"), e i programmi avviati col doppio clic (Clock,
MultiView). Per farlo girare ci sono `InitResident` che riempie il nodo dalla
RomTag, `TaggedOpenLibrary`, le funzioni private di icon.library (`GetIcon`,
`PutIcon`, le FreeList), i pacchetti di lock e cartelle alla porta dei volumi
dell'host, `Flood` in graphics, e il processo Workbench resta vivo dopo che
`LoadWB` è uscito. SYS: e RAM: senza `Disk.info` ricevono un'icona generata da
ami68x (in `~/.ami68x/icons`, sostituibile).

Avviando da un dischetto, SYS:, C:, S:, L:, DEVS: e FONTS: vanno sul dischetto
(se non dati con `-A`) e la cartella corrente diventa il volume `Work:`. Dal
Workbench funzionano:

* **le icone si trascinano**: i GEL di graphics (`InitGels`, `AddBob`,
  `SortGList`, `DrawGList`, `RemIBob`...) mostrano il Bob dell'icona in una
  finestra trasparente che segue il mouse, e il Workbench la sposta o la
  copia dove la lasci. Finché il tasto è premuto il mouse resta alla
  finestra che ha ricevuto la pressione, come su Amiga: il trascinamento
  segue il puntatore anche fuori dalle finestre Amiga e il rilascio arriva
  sempre;
* **icone a colori**: le GlowIcon (il formato delle icone di AmigaOS 3.5 e
  3.2, con fino a 256 colori propri) e le NewIcons si vedono nei loro colori
  veri, con la trasparenza, anche mentre si trascinano; l'icona scelta è la
  seconda immagine o, se manca, la prima scurita. Non serve Picasso96 né
  uno schermo a più colori: ami68x disegna l'immagine a colori direttamente
  nella finestra host, e ai programmi resta un'immagine a 8 colori con le
  penne più vicine. `PutDiskObject` (Snapshot, Informazioni) conserva la
  parte a colori. Il Workbench 3.1 disegna comunque la cornice delle icone;
  le icone PNG di AmigaOS 4 e AROS non sono ancora lette;
* **IPrefs e gli sfondi**: lanciando `LoadWB` da un disco, ami68x avvia
  prima `C:IPrefs` dello stesso disco, come fa la Startup-Sequence (`-p` lo
  salta). IPrefs resta attivo come processo suo e legge le preferenze da
  `ENV:Sys` (in `~/.ami68x/env/sys`), seguendole con `StartNotify`: un
  file salvato da un editor di preferenze arriva subito a IPrefs, per
  segnale o per messaggio. Con un `wbpattern.prefs` le finestre del
  Workbench e i cassetti hanno lo sfondo: un motivo 16x16 o un'immagine
  presa con i datatypes (IFF, GIF, PNG, BMP...). Il Workbench lo disegna
  con un hook di riempimento (`WA_BackFill`), che ami68x chiama all'apertura,
  al ridimensionamento e da `EraseRect`, dando all'hook una BitMap che punta
  alla finestra host; un'immagine a 24 bit resta in true color anche su uno
  schermo a 8 colori, e le icone ci stanno sopra con lo sfondo giusto.
  Un'immagine per la finestra principale larga 640 pixel o più è una carta
  da parati, non una piastrella: invece di ripeterla come farebbe
  workbench.library 3.1, ami68x la scala a riempire la finestra (proporzioni
  tenute, l'eccesso tagliato ai lati) e la riscala quando la finestra cambia
  misura; i cassetti tengono le loro piastrelle. Ci sono anche `LockPubScreenList` e `UnlockPubScreenList`. Il file si scrive
  con WBPattern dal dischetto Extras (montato come DF1:, o messo nella
  cartella di Work: come gli altri ADF): si apre dal Workbench, i preset e
  l'editor funzionano, e con Save o Use le finestre aperte cambiano sfondo
  subito. Lo sfondo dello schermo (fuori dalle finestre) non c'è, perché su
  ami68x lo schermo è il desktop dell'host. I programmi che si staccano
  dalla shell come IPrefs (startup `cback`) trovano il proprio seglist in
  `cli_Module` e restano caricati;
* **palette** (`palette.prefs`): IPrefs passa colori e penne a Intuition con
  la funzione privata `SetIPrefs`, e ami68x ricolora subito lo schermo del
  Workbench; il "reset" del Workbench che IPrefs chiede (`CloseWorkBench` e
  `OpenWorkBench`) riesce sempre senza chiudere le finestre, perché i colori
  sono già a posto. Così la palette MagicWB e lo sfondo convivono;
* **colori e penne**: il Workbench ha 8 colori, o quanti ne sceglie
  Preferenze ▸ ScreenMode (fino a 256, applicati subito). Le penne oltre le
  8 di sistema sono libere: `ObtainBestPen` ne dà una col colore esatto
  quando nessuna di quelle in uso va bene (secondo `OBP_Precision`),
  `ObtainPen` la prende (anche esclusiva) e `ReleasePen` la restituisce,
  come in graphics.library. Con MagicWB e 256 colori le immagini di
  Directory Opus e di MUI hanno i loro colori invece del più vicino degli 8;
* **uscire**: il menu Workbench ▸ Fine... o il gadget di chiusura della
  finestra del Workbench chiedono se chiudere tutto, e con "Esci" ami68x
  termina insieme ai programmi aperti. La domanda è in italiano o in
  inglese secondo la lingua del sistema (`AMI68X_LANG=it` o `en` la sceglie);
* **gadget di zoom**: le finestre con il gadget di ridimensionamento e
  quello di profondità hanno anche lo zoom (come su AmigaOS), che alterna
  la misura attuale con quella data da `WA_Zoom` o con la minima;
  `ZipWindow` fa lo stesso;
* **Shell** dal cassetto System: la shell ha `CD`, `Echo`, `Prompt`,
  `EndCLI`/`EndShell`, `Why`, `NewShell`/`NewCLI` integrati, e gli altri
  comandi vengono da C: del dischetto;
* **MultiView** apre i suoi requester e mostra le immagini con i datatypes
  (anche in schermi DBLPAL e simili) e i file di testo con `ascii.datatype`
  (una sottoclasse di `text.datatype`, scorrimento a righe e colonne;
  un file UTF-8 dell'host viene mostrato in Latin-1, il set dell'Amiga) e
  i documenti **AmigaGuide** (`.guide`) come li mostra `amigaguide.datatype`:
  i nodi (`@node`), gli attributi (`@{b}`, `@{i}`, `@{u}`, `@{fg shine}`,
  `@{bg fill}`, `@{plain}`...), i link come bottoni (`@{" Introduzione "
  link intro}`, anche verso un altro file: `altro.guide/main`), il testo
  `@wordwrap`/`@smartwrap` a capo alla larghezza della finestra, e sopra la
  riga di bottoni Contents, Index, Help, Retrace, Browse < e Browse >;
* **doppio clic affidabile**: gli `IntuiMessage` portano l'ora in cui il
  tasto è stato premuto davvero, non quella in cui il programma li legge,
  quindi un doppio clic resta tale anche se il Workbench era occupato fra i
  due clic; il tempo del doppio clic è quello del sistema host (almeno mezzo
  secondo). Il Bob di un'icona appare solo quando l'icona si sposta, e la
  sua finestra lascia passare i clic. Il clic che attiva una finestra conta
  anche come clic (su Windows SDL lo scartava, e un doppio clic su un'icona
  di una finestra inattiva diventava un clic singolo), e il rilascio del
  tasto torna alla finestra che ha ricevuto la pressione anche se nel
  frattempo se n'è aperta un'altra sotto il puntatore;
* **finestra principale con gli slider**: se `ENVARC:Sys/wbconfig.prefs`
  manca, ami68x ne scrive uno in cui la finestra del Workbench è una
  finestra normale (500×220, con gli slider in basso e a destra) invece di
  uno sfondo grande quanto il desktop. Workbench ▸ Backdrop e poi
  Window ▸ Snapshot ▸ Window la rimettono come sfondo;
* lo scorrimento e il ridimensionamento delle finestre: Intuition tiene la
  `DamageList` del layer (con `LAYERREFRESH`), `BeginRefresh`/`BeginUpdate`
  limitano il disegno alla zona da rinfrescare ed `EndUpdate(..., TRUE)` la
  svuota, così il Workbench ridisegna le icone che un ingrandimento scopre;
* **Ed** dal dischetto: le letture con `PutMsg` alla console aspettano il
  tasto senza fermare il programma, e `ACTION_DISK_INFO` dà a Ed la sua
  finestra per i menu.

In `libs/` c'è anche la `icon.library` 46.4 di IconLib (freeware di Peter
Keunecke, Aminet `util/libs/IconLib_46.4.lha`, vedi `libs/LEGGIMI.txt`):
`-L icon.library` la usa al posto di quella di ami68x. È sperimentale: le
icone classiche vanno, ma alcune GlowIcon su uno schermo a 8 colori escono
vuote. La `icon.library` di ami68x, usata di serie, mostra le GlowIcon a
colori, anche su questo schermo.

#### Temi di icone: NewIcons e GlowIcons da Aminet

Con `-I` il Workbench (e ogni programma che usa icon.library) mostra le
icone di un set al posto di quelle dei dischi. Il set può essere una
cartella di file `.info` o direttamente l'archivio LhA come si scarica da
Aminet, senza estrarlo: ami68x legge da sé gli archivi LhA (metodi
`-lh0-`, `-lh5-`, `-lh6-`, `-lh7-`, intestazioni di livello 0, 1 e 2, CRC
controllato). Per esempio:

* **NewIcons 4.6** (Aminet `util/wb/NewIcons46.lha`, freeware, liberamente
  distribuibile ad archivio intatto): le icone di tutto il Workbench
  (cassetti, editor delle preferenze, Shell, Clock, i `def_` per dischi,
  RAM, cassetti, programmi e progetti);
* **StandardGlowIcons** (Aminet `pix/gicon/StandardGlowIcons.lha`): una
  raccolta di migliaia di GlowIcon di vari autori, ordinata per categoria.

```
$ ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf -M DF1=extras.adf \
         -I StandardGlowIcons.lha -I NewIcons46.lha DF0:C/LoadWB
C:\Amiga> ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf -I NewIcons46.lha DF0:C/LoadWB
```

Si possono dare più set: si cerca prima nel primo, poi negli altri. La
variabile `AMI68X_ICONS` fa lo stesso (i set separati da `;`), così il tema
vale per ogni avvio. Gli zip per Windows e macOS hanno accanto ad ami68x
`NewIcons46.lha`, l'archivio di Aminet così com'è (la sua licenza ne
permette la distribuzione ad archivio intatto; `tools/fetch-newicons.sh` lo
scarica e ne controlla lo SHA-256 durante la build). Gli altri set non sono
inclusi: si scaricano da Aminet, ognuno con la sua licenza. Per GlowIcons lo
fa la finestra delle impostazioni, se lo scegli e non c'è.

L'archivio può stare anche dentro un disco montato con `-M`: `-I
DH0:Icone/NewIcons46.lha`, oppure solo il nome, che se non c'è sul PC si
cerca nella cartella `Icone` (o `Icons`) dei dischi montati. ami68x lo
legge direttamente dall'immagine, prima che il sistema parta. L'HDF fatto
da `tools/crea-hdf-wb31.py` ha già in `DH0:Icone` i due archivi scaricati da
Aminet, così basta:

```
ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:
ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:
```

Come si sceglie l'icona: un'icona letta da disco prende l'immagine dell'icona
del set con lo stesso nome (Prefs, Font, Shell, Clock...); se ce ne sono più
d'una, quella le cui cartelle somigliano di più al percorso dell'icona
(`Prefs/Font` preferisce `Prefs/Font.info` o `Preferences/1/Font.info` a un
`Font.info` qualsiasi), e un cassetto o un disco prende solo l'icona di un
cassetto o di un disco, un programma o un progetto solo quella di un
programma o di un progetto. Le icone dei volumi usano `def_RAMdisk`/`RAM`
per RAM:, `HD`/`Harddisk` per i volumi dell'host, `def_disk` per i
dischetti; le stampanti, le keymap e i monitor di `Devs` anche
`Printer`/`Keymap`/`Monitor`. Le icone inventate per i file senza `.info`
(`GetDiskObjectNew`, `GetDefDiskObject`) sono `def_disk`, `def_drawer`,
`def_tool`, `def_project`, `def_trashcan` del set. Un'icona che il set non
ha resta la sua.

L'icona tiene tutto il resto di suo (tipo, default tool, tool types, finestra
del cassetto). Siccome le immagini del set sono di solito più grandi, le
posizioni salvate per le icone originali vengono allargate in proporzione
(righe e colonne del cassetto restano tali), e così la finestra del cassetto;
ciò che `PutDiskObject` riscrive (Snapshot, Informazioni) è l'icona
originale, con la sua immagine e la sua posizione se non è stata spostata:
il tema non entra nei dischi. `-v` mostra quale file del set è stato scelto
per ogni icona.

Limiti: niente `DOS\6`/`DOS\7` (nomi lunghi), niente cambio di dischetto
a programma avviato, il `Delete` integrato della mini-shell lavora solo
sull'host.

### Avviare un disco intero: Startup-Sequence e installazione su HDF

Dato il nome del solo device, ami68x avvia il disco come un Amiga: esegue
`S:Startup-Sequence` (e quindi `S:User-Startup`, IPrefs, `LoadWB`...):

```sh
tools/mkadf.py wb31.hdf -n Workbench --size 134217728   # un HDF vuoto da 128 MB (FFS)
ami68x -n -w -M DF0=install.adf -M DF1=workbench.adf -M DF2=locale.adf \
       -M DF3=extras.adf -M DF4=fonts.adf -M DF5=storage.adf -M DH0=wb31.hdf \
       DF0:Installer DF0:Install/Italiano               # l'Installer, come dal Workbench
ami68x -M DH0=wb31.hdf DH0:                              # poi: avvio dall'HDF
```

Così si può installare AmigaOS 3.1 con l'**Installer vero** dai propri
dischetti su un HDF e poi usarlo come disco di sistema. All'avvio da disco
`SYS:`, `C:`, `S:`, `L:`, `DEVS:`, `FONTS:`, `LIBS:` ed `ENVARC:`
(`Prefs/Env-Archive`) puntano al disco, `RAM:` parte vuota, e se su `LIBS:`
ci sono `workbench.library` e `locale.library` si usano quelle (con la
`locale.library` del disco e `ENVARC:Sys/locale.prefs` il Workbench parla
italiano, con date e numeri locali).

Tutto questo, e il resto, lo fa da solo `tools/crea-hdf-wb31.py` (Python 3
e ami68x, nient'altro): dai propri ADF di Workbench 3.1 (Install, Workbench,
Locale, Extras, Fonts, Storage; riconosciuti dal nome del volume) fa un HDF
pronto da usare:

```sh
tools/crea-hdf-wb31.py --adf cartella-con-gli-adf --out wb31.hdf
ami68x -M DH0=wb31.hdf DH0:                             # o con -I NewIcons46.lha
ami68x -M DH0=wb31.hdf -I StandardGlowIcons.lha DH0:    # GlowIcons da DH0:Icone
```

1. un HDF vuoto da 128 MB con `tools/mkadf.py`;
2. l'Installer originale in italiano, i cui bottoni ami68x preme da solo
   (`--interattivo`: li premi tu; `--lento 3` su un computer lento);
3. da Aminet: Directory Opus 5, NoWinED, MUI 3.8, SnoopDos, ToolManager 2.1,
   MagicMenu, MultiCX, iTidy, Annotate e LhA, estratti da ami68x stesso
   (`ami68x -X archivio.lha cartella`, anche un `.run` autoestraente come
   `lha.run`) e copiati sull'HDF col `Copy` del Workbench;
4. Workbench in italiano (`locale.prefs`) a 256 colori (`screenmode.prefs`)
   con i primi 8 di MagicWB (`palette.prefs`; `--senza-magicwb` tiene i 4
   grigi del 3.1, e le icone
   MagicWB di MUI e degli altri programmi hanno i colori giusti solo con
   la palette), come sfondo l'immagine di ami68x
   (`dist/logo/ami68x-sfondo.png`, negli zip `ami68x-sfondo.png`; `--sfondo`
   per un'immagine propria, `--senza-sfondo` per il marmo generato), icone disposte nei cassetti, `S:User-Startup` per
   MUI e DOpus, e ToolManager con una barra delle icone dei programmi
   (a colori con un tema `-I`) e le stesse voci nel menu Strumenti;
5. in `DH0:Icone` gli archivi di NewIcons 4.6 e StandardGlowIcons scaricati
   da Aminet, intatti, per `-I` (`--senza-icone` per non metterli).

Le Preferenze funzionano dall'HDF, compresa `ScreenMode` (i modi PAL e RTG,
con le frequenze calcolate dai `MonitorSpec` di graphics.library).

**La risoluzione del Workbench.** In ami68x il Workbench è il desktop del
PC, quindi la risoluzione scelta in ScreenMode dice quanto è grande un pixel
dell'Amiga sul monitor, come cambiare risoluzione su un Amiga: i pixel più
grandi con cui le colonne e le righe scelte stanno tutte nel desktop. Su un
desktop di 1920 x 1080: PAL HighRes (640x256) dà pixel 3 volte più grandi,
640x480 2,25, HighRes Laced (640x512) 2, come senza preferenza, 800x600 1,8,
SuperHighRes 1,5, 1024x768 1,4; mai meno di 640 colonne, né pixel più piccoli
di quelli del PC. Dove la scala non è intera, solo il bordo fra due pixel
dell'Amiga è sfumato, in proporzione: le scritte restano nitide e regolari.
**Usa** e **Salva** la applicano subito, senza riavviare: le finestre aperte
cambiano dimensione sul monitor, quelle che riempivano lo schermo lo riempiono
di nuovo e nessuna resta fuori. **Salva** la ritrova anche all'avvio seguente.
Su Windows il Workbench usa i pixel veri del monitor anche con la scala dello
schermo al 125% o 150%. Il numero di colori si applica subito.

AmigaOS resta di Cloanto: lo script non contiene nulla di suo e l'HDF che
ne esce è per uso personale.

Gli script girano con un interprete nativo: `If`/`Else`/`EndIf` (`EXISTS`,
`WARN`, `ERROR`, `FAIL`, `NOT`, `EQ`/`GT`/`GE`, `VAL`), `Skip`/`Lab`,
`Quit`, `FailAt`, variabili locali e globali (`Set`, `SetEnv`, `Get`,
`GetEnv`, `UnSet`, `$var`), `Path ... ADD`, `Execute` con `.KEY`, `.BRA`,
`.KET`, `.DOLLAR`, `.DEF` e `<nome$predefinito>`, e redirezioni scritte
prima del comando (`Run >NIL: prog`). `SetPatch` e i driver di
`DEVS:Monitors` vengono saltati (non servono). Ci sono anche gli assign
multipli (`Assign ADD`, `Assign DEFER`/`PATH`): `Open`, `Lock` e `LoadSeg`
cercano in tutte le cartelle di un assign, come fa MUI con
`Assign ADD LIBS: MUI:Libs`. Gli handler di `L:` (come `Queue-Handler`) si
caricano dal disco.

Per l'Installer servivano i gadget personalizzati costruiti a mano (con il
loro hook in `MutualExclude`) e `ObtainGIRPort` che dia una copia del
RastPort; per il resto di AmigaOS: `AddBuffers`, `StrToDate`, gli oggetti con
nome di utility (`AddDataTypes`), `Pack`/`UnpackStructureTags`,
`Allocate`/`Deallocate`, `ReadPixelLine8`, `WriteChunkyPixels`,
`Get`/`SetRPAttrsA`, `ScalerDiv` ed `expansion.library` con le BootNodes.

Provati sull'HDF così installato: Directory Opus 5.107 (lister, barra dei
pulsanti, date in italiano), ToolManager 2.1 in `WBStartup` (dock con i
bottoni, voci nel menu Strumenti del Workbench, AppIcon, programmi avviati
come da Workbench o da CLI), MUI 3.8, NoWinED, le preferenze di MagicMenu
3.1, SnoopDos, iTidy, Annotate. Per ToolManager: `CreateMenusA` di GadTools
accetta anche un array di sole voci (così il Workbench costruisce il menu
Strumenti), `NewLoadSeg` di dos.library, e una console `CON:` con l'opzione
`AUTO` apre la finestra solo alla prima lettura o scrittura.
Dai cassetti del 3.1 girano anche ShowConfig, MEmacs, Ed e KeyShow. Per
loro: le eccezioni (line-A, line-F, istruzione illegale, `TRAP #n`) vanno al
`tc_TrapCode` del task con il frame del 68030 invece di finire in una Guru
(ShowConfig prova così le istruzioni della MMU); `$DFF004` e `$DFF07C` si
leggono e dicono Alice e Lisa (chipset AGA PAL), e la memoria chip sta in
`$1000-$1FFFFF`; `PubScreenStatus` e gli schermi pubblici con `SA_PubName`;
`BuildEasyRequestArgs`, `BuildSysRequest`, `SysReqHandler` e
`FreeSysRequest` (il requester è la finestra di messaggi dell'host e la
risposta è già pronta, come chiede MUI); `pr_ReturnAddr` punta, come su un
Amiga, alla parola con la misura dello stack (sp all'avvio + 4): le startup
che ritrovano lo stack da lì all'uscita (KeyShow) tornano al posto giusto.
HippoPlayer no: suona programmando direttamente Paula e i CIA. Con un
`wbpattern.prefs` in `ENVARC:Sys` la finestra del Workbench e i cassetti
hanno lo sfondo dall'avvio, e un tema (`-I`) dà le icone a colori anche ai
cassetti che non ne hanno una nel set (con il suo `def_drawer`).

Gira anche ABasiC di MetaComCo (il BASIC del 1985 sul dischetto "CLI1.0",
Kickstart 1.0/1.1). Per lui: `LoadSeg` conta gli hunk ai blocchi
CODE/DATA/BSS come AmigaOS, non agli `HUNK_END` (il suo linker ne scrive uno
due volte); la dos.library ha l'ingresso a `-28` del Kickstart 1.x, con cui
si chiamano le routine BCPL di AmigaDOS (`D0` = la global): ci sono quelle
che ABasiC usa per avviare il CON-handler sulla propria finestra (RAW se
`dn_Startup` = -1) e chiuderlo con `ACTION_END`; `Open("*")` apre la console
di `pr_ConsoleTask`, e `GetConsoleTask`/`SetConsoleTask` la leggono e la
cambiano. Prova: `tests/vbcc/bcplcon.s`.

### Chip custom e Deluxe Paint IV

Alcuni programmi system-friendly toccano comunque i chip in pochi punti:
Deluxe Paint IV accende e spegne il DMA dei bitplane con `DMACON` e usa il
blitter da sé, tra `OwnBlitter()` e `DisownBlitter()`. ami68x ora li serve
(`src/chip_custom.c`):

* la pagina dei registri (`$DFF000`) resta non mappata; ogni accesso
  manda un fault, e l'istruzione x86 che lo ha fatto (un load o uno store,
  del JIT o dell'interprete) viene eseguita sui registri e poi saltata. Va
  su Linux, Windows e macOS (anche sotto Rosetta 2);
* si leggono `DMACONR` (con `BZERO` del blitter; `BBUSY` mai acceso: il
  blit finisce appena parte), `INTENAR`, `INTREQR`, `ADKCONR`, la posizione
  del pennello elettronico (`VPOSR`/`VHPOSR` seguono l'orologio dell'host,
  un quadro PAL di 313 righe ogni 20 ms), gli ID di Alice e Lisa, i tasti del
  mouse rilasciati e la seriale libera; gli altri registri tengono quello che
  vi si scrive;
* il blitter lavora subito, sulla memoria, quando si scrive `BLTSIZE` (o
  `BLTSIZH` dell'ECS): quattro canali, scorrimenti, maschere, modo
  discendente, riempimento inclusivo ed esclusivo, linee;
* uno schermo qui è una tela di pixel: quando un blit tocca i bitplane di uno
  schermo, le parole si leggono e si scrivono sui pixel mostrati (finestre
  comprese), e i piani in memoria ricevono la stessa parola;
* graphics.library rispetta i `minterms` che un programma scrive da sé nel
  RastPort (`Draw`, `PolyDraw`, `RectFill`: Deluxe Paint inverte così un
  solo bitplane per il mirino e per lo strumento scelto), e un RastPort senza
  layer sulla BitMap di uno schermo disegna su quello che lo schermo mostra,
  come su un Amiga, dove sono la stessa memoria;
* i requester di Intuition (`struct Requester`, con `Request` ed
  `EndRequest`): Deluxe Paint costruisce così le sue finestre di dialogo
  ("Choose Screen Format", "Load Picture"). Il requester ha il suo layer e il
  suo RastPort (`ReqLayer`), i suoi gadget (anche aggiunti con `AddGList`
  passando il requester), blocca i gadget della finestra finché è aperto e
  manda `IDCMP_REQSET` e `IDCMP_REQCLEAR`; un gadget `ENDGADGET` lo chiude;
* `DOSBase->dl_Root` con `RootNode` e `DosInfo`: i programmi scritti per
  l'1.3 scorrono da sé `di_DevInfo` per elencare dischi e assign, senza
  `LockDosList` (il bottone "Disks" del requester di Deluxe Paint);
* una View propria del programma (`InitView`, `MakeVPort`, `MrgCop`,
  `LoadView`): Deluxe Paint suona così le animazioni, con una copper list
  per BitMap scambiate in `LOFCprList`. Ogni copper list ricorda la BitMap
  del suo ViewPort, `LoadView` la mostra sullo schermo davanti e
  `LoadView(GfxBase->ActiView)` restituisce lo schermo;
* printer.device stampa su file, nella cartella `AMI68X_PRINTDIR` (se no in
  quella corrente): il testo (`CMD_WRITE`, `PRD_RAWWRITE`, senza i comandi
  ESC) in `ami68x-print.txt`, un RastPort (`PRD_DUMPRPORT`, il "Print" di
  Deluxe Paint) in `ami68x-print-001.png`, `-002`...; la PrinterData dice
  una stampante a colori da 300 dpi, 8 per 11 pollici;
* `SetPrefs` conserva le preferenze che `GetPrefs` poi restituisce (Deluxe
  Paint vi tiene le impostazioni di stampa); un gadget LONGINT aggiorna
  `si_LongInt` anche se lo si lascia con un clic invece che con Invio;
* uno schermo con `TopEdge` (la palette e i "Ranges" di Deluxe Paint, bassi
  e in fondo allo schermo) apre la sua finestra sopra lo schermo aperto per
  ultimo, scesa di tanto quanto il suo `TopEdge`;
* `BltBitMap` e `BltBitMapRastPort` da una BitMap con `BytesPerRow` a zero
  ripetono sempre la stessa riga: Deluxe Paint allunga così i disegni dei
  pulsanti sugli schermi più fitti del Lo-Res;
* gli schermi Extra Halfbrite (64 colori: i secondi 32 sono i primi a metà
  luminosità) e HAM (6 e 8 piani) si vedono con i loro colori (test
  `mezzetinte`).

Deluxe Paint IV è del 1991 e moltiplica la memoria libera a 32 bit: con più
di circa 32 MB il conto va in negativo e dice "Not enough memory to animate",
come su un Amiga espanso così. Ai programmi che si chiamano `DPaint...` o
`DeluxePaint...` ami68x fa quindi dire da `AvailMem` al massimo 30 MB (la
memoria resta tutta, `MEMF_TOTAL` dice il vero). Per un altro programma con lo
stesso difetto, o per un altro limite, c'è l'opzione `-a`:

```sh
ami68x -a 30 programma
```

`AMI68X_CHIPLOG=1` scrive su stderr ogni accesso ai registri e ogni blit.
Con Deluxe Paint IV ora si disegna: linee, rettangoli, cerchi pieni,
riempimento, aerografo, palette, pennelli presi dallo schermo e stampati,
si caricano e si salvano immagini IFF e animazioni ANIM dai suoi requester,
si stampa (su file), si scrive con i font del disco, e le animazioni a più
fotogrammi si suonano.
Restano fuori il copper, gli sprite, l'audio di Paula e gli interrupt
dei chip: servono ai giochi, non a questi programmi.

### CIA, porte di gioco e giochi del Workbench

I piccoli giochi che girano in una finestra del Workbench (MiniArcanoid,
WBArmy, WBsteroids da Aminet) leggono da sé il tasto del mouse e il fuoco
del joystick sul CIA-A, il joystick in `JOY1DAT`, e aprono lowlevel.library.
Fuori dal modo WHDLoad ami68x ora li serve (`src/chip_host.c`):

* le pagine dei CIA (`$BFE001`, `$BFD000`) vanno per fault come quella dei
  chip custom. `PRA` del CIA-A dice il tasto sinistro del mouse (bit 6) e il
  fuoco della porta 1 (bit 7); i timer contano al ritmo dell'E clock
  (709379 Hz) sull'orologio dell'host, il TOD a 50 Hz sul CIA-A e a 15625 Hz
  sul CIA-B; gli altri registri tengono quello che vi si scrive;
* `JOY0DAT` segue il puntatore, `JOY1DAT` il joystick o il gamepad (e, nella
  finestra di ami68x, le frecce con Ctrl o Alt destro come fuoco),
  `POTGOR` il tasto destro e quello centrale;
* lowlevel.library è nativa (`src/lowlevel.c`): `ReadJoyPort` (mouse sulla
  porta 0, joystick o gamepad con i suoi tasti sulla porta 1), `GetKey`,
  `QueryKeys`, `GetLanguageSelection`, `ElapsedTime`. Quella del disco del
  Workbench 3.1 non parte, perché cerca il keyboard.device.
  `AddKBInt`, `AddTimerInt` e `AddVBlankInt` restituiscono un handle ma la
  funzione non viene chiamata;
* un programma che mette i suoi vettori nella tabella delle eccezioni (a
  `vec*4`, VBR 0; WBArmy lo fa per le sue `TRAP`) li vede usati per i
  vettori da 4 a 11 e da 32 a 47, prima di `tc_TrapCode`.

WBArmy usa un suo font: va installato con il suo `InstallFont`, o indicato
con `-A FONTS=<cartella dei suoi font>`. Prova: `tests/vbcc/hardware.s`.

## NetBSD/amiga (sperimentale)

ami68x sa avviare anche un sistema Unix: **NetBSD/amiga**, sul processore e
sulla macchina che gli servono (Amiga 4000, 68030 con MMU, 68882, orologio,
porta seriale e dischi IDE). È una modalità a parte: non usa AmigaOS né
Kickstart, e il Workbench e i giochi non ne sono toccati.

Servono due file da
`https://cdn.netbsd.org/pub/NetBSD/NetBSD-11.1/amiga/`, che non fanno parte di
ami68x: il kernel `binary/kernel/netbsd-INSTALL.gz` (va bene così com'è) e il
disco di installazione `installation/miniroot/miniroot.fs.gz` (da scompattare).
Da PowerShell o dal Prompt dei comandi:

```
ami68x --netbsd netbsd-INSTALL.gz miniroot.fs
```

La console è la finestra da cui si avvia. Alla domanda sulla tastiera si
risponde `6` (us: la tastiera vera è quella dell'host); a «(I)nstall or
(U)pgrade?» Ctrl+C porta alla riga di comando. **Prima di uscire** si dà `halt`
e si aspetta «The operating system has halted»; poi Ctrl+] chiude ami68x.

- Fino a due immagini di disco, senza intestazioni; NetBSD ci scrive: usare
  una copia. Con due dischi il kernel parte dall'**ultimo**: prima il disco da
  riempire, poi `miniroot.fs`.
- `-m <MB>` memoria (64 se non indicato), `-s` utente singolo, `-a` chiede il
  disco di avvio.
- `-g` lo schermo dell'Amiga in una finestra, con tastiera e mouse (sotto).

### Il sistema completo e il server X

Il modo più semplice è `ami68x-netbsd.zip`, fra i file della
[release v0.2.37](https://github.com/secur-hub/ami68x/releases/tag/v0.2.37): il
kernel e un disco da 2 GB con NetBSD 11.1 già installato, compilatore C e X
compresi. Si scompatta nella cartella di ami68x e su Windows si apre
`NetBSD.cmd`. Licenze e indirizzo dei sorgenti sono nello zip.

Altrimenti, con il kernel `binary/kernel/netbsd-WSCONS.gz` e un disco su cui
NetBSD è installato:

```
ami68x --netbsd netbsd-WSCONS.gz netbsd.img -g -m 128
```

Lo schermo è di 640×400 punti a 256 colori. Si entra come `root`; `startx`
avvia il server X con il gestore di finestre `ctwm` e un terminale: il menu si
apre con il tasto sinistro sullo sfondo. Per finire, `shutdown -h now`, e
quando appare «The operating system has halted» si chiude la finestra.

- Un clic prende il mouse, F11 lo lascia; F12 o Alt+Invio, schermo intero.
- La tastiera va lasciata americana dentro NetBSD: ami68x traduce i caratteri
  della tastiera vera (`@ # [ ] { } | \` compresi). Le lettere accentate non
  si possono scrivere.
- La finestra da cui si avvia diventa la seconda porta, `tty00`.
- La macchina va veloce quanto il PC permette, con l'orologio giusto. Su un
  portatile con un Core i3-1005G1: circa 40 secondi per arrivare a `login:`,
  poi uno o due minuti perché `startx` mostri le finestre. Il primo avvio dura alcuni
  minuti in più, perché NetBSD prepara l'elenco dei caratteri.
- **Installazione**: provata con tutti i set di NetBSD 11.1, compilatore e X
  compresi (circa 820 MB su un disco da 2 GB), scompattandoli a mano dalla riga
  di comando del miniroot. Il programma di installazione guidata non è stato
  provato. Il disco deve avere la tabella delle partizioni dell'Amiga (RDB).
- Provati: avvio e spegnimento, `cc`, X con terminale, menu, tastiera e mouse,
  rete interna (`lo0`). Mancano la rete verso l'esterno, l'audio e i dischetti.

## Perché non come WinUAE

| | WinUAE | ami68x |
|---|---|---|
| Cosa emula | tutto l'Amiga: CPU, chip custom, Kickstart | solo la CPU |
| Sistema operativo | Kickstart/Workbench originali, emulati | reimplementato nativamente |
| File | disco virtuale / directory montata | file dell'host, percorsi Amiga mappati |
| Finestra | schermo Amiga emulato | finestre native dell'host (SDL), o il terminale per i programmi CLI |
| Giochi/demo che usano l'hardware | ✅ | ✅ quelli installati con WHDLoad (chip emulati solo per loro); ❌ quelli che partono da un dischetto senza WHDLoad (segnalati con un messaggio chiaro) |
| Programmi "system-friendly" | ✅ | ✅ più veloci e integrati nell'host |

## Come funziona

**Memoria.** I 4 GB dello spazio di indirizzamento 68k sono riservati come un'unica
mappatura host: un indirizzo Amiga `a` sta in `g_mem + a`, quindi non serve nessun
controllo dei limiti. Sono mappate la "chip RAM" (2 MB a `$0`) e la "fast RAM"
(a `$40000000`). L'area della ROM resta non mappata: un programma
che scrive direttamente sull'hardware viene fermato con un messaggio che lo
spiega, invece di comportarsi in modo strano. Anche la pagina dei chip custom
(`$DFF000`) è non mappata, ma i suoi accessi vengono eseguiti sui registri
(vedi "Chip custom e Deluxe Paint IV"), e così quelli dei CIA (vedi "CIA,
porte di gioco e giochi del Workbench"). Il 68k è
big-endian: ogni accesso passa da un `bswap`.

**Traduzione.** Ogni istruzione viene decodificata una sola volta in un `insn_t`,
con le parole di estensione già lette e gli indirizzi PC-relativi già risolti.
Le istruzioni vengono poi raggruppate in blocchi base messi in cache
(`translate.c`). Il backend x86-64 (`jit_x64.c`):

* emette inline le istruzioni comuni (MOVE, MOVEM, ALU, LEA, Bcc/DBcc,
  BSR/JSR/RTS, shift anche con il conteggio in un registro, MUL…), il 97-98%
  del codice; il resto chiama gli handler C dell'interprete, così la semantica
  è sempre la stessa; i casi rari di un'istruzione inline (per esempio uno
  shift di 0 o di più di 31 posizioni) saltano a uno stub fuori linea che
  chiama l'handler;
* fa un'**analisi di liveness dei condition code** che continua nei blocchi
  successivi (decodificando le loro prime istruzioni): i flag che nessuno
  legge non vengono calcolati; il codice successivo esaminato diventa una
  dipendenza del blocco, così se viene modificato il blocco si ritraduce;
* tiene i registri 68k più usati in **registri x86** (quattro: `r10`, `r11`,
  `r14`, `r15`), e **anche tra un blocco e l'altro**. I blocchi normali usano
  tutti lo stesso insieme globale, i quattro registri più usati dal codice
  tradotto fino a quel momento (ricalcolato dopo 32, 64, 128... blocchi;
  se cambia, le traduzioni ripartono da zero al primo momento sicuro), e
  quindi lungo i salti concatenati i registri restano dove sono, anche
  attraverso blocchi che non li toccano. Un ciclo chiuso in un blocco sceglie
  i suoi, mettendo quelli in comune con l'insieme globale negli stessi
  registri x86. Ogni blocco ha una "mappa" dei registri: un salto fra due
  blocchi con la stessa mappa va dritto dopo i caricamenti del blocco di
  arrivo, altrimenti passa per un piccolo **adattatore** generato al momento
  del collegamento, che sposta solo i registri diversi. Anche la cache dei
  salti indiretti (`RTS`, `JMP (An)`) conosce le mappe. I registri tornano
  nella `cpu_t` solo quando si esce verso il dispatcher o prima di chiamare
  un handler C;
* esegue `cmp` + `bcc` con un solo `jcc` x86 quando i flag host sono ancora validi;
* **concatena i blocchi**: le uscite verso indirizzi noti diventano un solo
  `jmp` verso il blocco successivo, collegato la prima volta; il salvataggio
  del PC per il dispatcher sta in uno stub fuori dal percorso veloce;
* per `RTS`/`JMP (An)` usa una **cache delle destinazioni indirette**.

**Codice automodificante** (comune su Amiga). Ogni chunk di 256 byte che contiene
codice tradotto è marcato in una bitmap. Ogni store la controlla e, se il chunk è
marcato, butta via esattamente i blocchi sovrascritti e scollega i salti
concatenati verso di loro. Non serve nemmeno `CacheClearU()`.

**Chiamate di sistema.** Ogni libreria ha una vera tabella di salto
(`JMP abs.l` a −6, −12, …), quindi anche `SetFunction()` funziona. Lo stub di
destinazione contiene un opcode line-A (`$Axxx`, libero su Amiga) che passa il
controllo alla funzione C corrispondente. I nomi, gli offset e i registri delle
funzioni vengono dai file `.fd` ufficiali (`tools/gen_lvo.py`).

**Implementato nativamente:**

* `exec`: memoria (AllocMem/Vec, pool), liste, segnali, porte e messaggi,
  semafori, `RawDoFmt`, `SetFunction`, `Supervisor`, I/O verso i device;
* `dos`: Open/Read/Write/Seek con buffering, lock, Examine/ExNext/ExAll,
  `ReadArgs` completo, `VPrintf`/`VFPrintf`, pattern `#?` (MatchFirst…), variabili,
  LoadSeg/RunCommand, date; handler AmigaDOS veri per i device montati;
* **processi figli**: `SystemTagList()` ed `Execute()` passano da una mini-shell
  con redirezioni `>`, `>>`, `<`, il comando `Delete` integrato e un path dei
  comandi (directory corrente, directory del programma principale, `-P dir`,
  `C:`). Il figlio gira in modo sincrono nello stesso emulatore, con il proprio
  stack, i propri argomenti e la propria `PROGDIR:`; un suo `Exit()` termina solo
  lui; al termine il suo codice tradotto viene scartato;
* `utility`; le librerie matematiche IEEE doppia e singola e FFP, tutte su `libm`
  dell'host; `timer.device`; FPU 68881/68882.

**Percorsi.** I nomi Amiga vengono mappati su directory host tramite assign,
senza distinguere maiuscole e minuscole come nei filesystem Amiga:
`SYS:` è la directory corrente, poi `RAM:`, `T:`, `ENV:`, `PROGDIR:`,
`HOST:` (la radice `/`) e quelli aggiunti con `-A NOME=dir`.
In output, i caratteri ISO-8859-1 e le sequenze CSI (`$9B`) della console Amiga
vengono convertiti in UTF-8 e ANSI per il terminale.

## Uso

```sh
make                  # con SDL2 (libsdl2-dev) le finestre funzionano
./ami68x              # la finestra delle impostazioni, o subito il Workbench
./ami68x --impostazioni   # la finestra delle impostazioni, sempre
./ami68x programma_amiga [argomenti...]

  -t           traccia ogni chiamata di libreria (stile strace)
  -v           statistiche di traduzione/JIT all'uscita
  -i           solo interprete (senza JIT)
  -w           avvia come da Workbench: niente CLI, messaggio WBStartup con il
               programma e i file che seguono come WBArg (progetti)
  -s           fermati alla prima funzione di libreria non implementata
  -m <MB>      fast RAM (default 64)
  -a <MB>      AvailMem dice al massimo tanta memoria libera: per i programmi
               vecchi che sbagliano i conti con di più (Deluxe Paint: 30 da solo)
  -S <KB>      stack (default 256)
  -A NOME=dir  aggiungi un assign (anche verso un disco montato: -A C=DF0:C)
  -L nome      usa la libreria nome da disco (LIBS:), non quella di ami68x,
               es. -L workbench.library
  -P dir       aggiungi una directory al path dei comandi (processi figli)
  -M NOME=file monta un device servito da un handler AmigaDOS: file è una
               voce DOSDrivers, una MountList, l'handler stesso o
               un'immagine di disco (ADF/HDF), es. -M DF0=disco.adf
  -n           avviato da un disco, non montare gli ADF/HDF della cartella
               corrente (Work:) come dischi in più
  -p           LoadWB da un disco: non avviare prima C:IPrefs del disco
  -I set       mostra le icone di un set: una cartella di .info o un archivio
               LhA, es. NewIcons46.lha o StandardGlowIcons.lha da Aminet;
               ripetuto, i set seguenti fanno da riserva (anche
               AMI68X_ICONS, i set separati da ';')
  -z N         scala delle finestre, anche 1.5 (default 2)

./ami68x --whdload Gioco.slave|Gioco.info [opzioni WHDLoad]   un gioco WHDLoad
./ami68x --whdinfo Gioco.slave                                cosa chiede lo Slave
```

### Su Windows

`ami68x.exe` è lo stesso programma compilato per Windows a 64 bit (Intel/AMD):
un solo file, con SDL2 dentro: un doppio clic apre la [finestra delle
impostazioni](#con-un-doppio-clic-la-finestra-delle-impostazioni) (o subito il
Workbench). È un programma Windows, senza console sua: il doppio clic, un
disco o un gioco aperti da Esplora file e i giochi avviati dal Workbench non
aprono nessuna finestra di console. Dal Prompt dei comandi o da PowerShell si
usa `ami68x` (in PowerShell `.\ami68x`), che è `ami68x.com`: un piccolo
programma da console accanto ad `ami68x.exe`, che lo avvia con gli stessi
argomenti, la stessa console e gli stessi canali (una pipe o un file restano
tali), aspetta che finisca e ne restituisce il codice d'uscita. Scritto senza
estensione, Windows prende `.com` prima di `.exe`. Lanciato con il nome
intero, `ami68x.exe` scrive comunque nella console da cui parte
(`AttachConsole`), ma il Prompt non lo aspetta. Un programma CLI Amiga aperto
da Esplora file (*Apri con ami68x*, *Invia a*) ha invece una console sua, per
vedere cosa scrive, che resta aperta fino a un tasto. (La v0.2.24 aveva
`ami68xw.exe` per il doppio clic: le associazioni fatte con lui tornano da
sole ad `ami68x.exe`.) Il JIT genera codice per la convenzione di chiamata di Windows, i
task Amiga girano su fiber, la memoria Amiga è riservata con `VirtualAlloc`.

```
C:\Amiga> ami68x -L workbench.library -A LIBS=libs -M DF0=wb.adf DF0:C/LoadWB
C:\Amiga> ami68x -A LIBS=C:\Amiga\libs programma
C:\Amiga> ami68x --whdload C:\Giochi\OscarAGA\OscarAGA.Slave
```

RAM: sta nella cartella temporanea di Windows (`%TEMP%\ami68x-ram-0`; avviando da
un disco `ami68x-ram-0-boot`, vuota a ogni avvio, e con più ami68x aperti insieme
una ciascuno: `-boot-2`, `-boot-3`...), ENV: e le
icone dei volumi in `%USERPROFILE%\.ami68x`. Per compilarlo da Linux servono
mingw-w64 (`gcc-mingw-w64-x86-64`) e il pacchetto mingw di SDL2
(`SDL2-devel-2.x-mingw.tar.gz` da github.com/libsdl-org/SDL/releases):

```sh
make windows SDL2_WIN=SDL2-2.30.9/x86_64-w64-mingw32 PNG_WIN=prefisso   # -> ami68x.exe
```

`tools/build-windows.sh` fa tutto da solo (scarica SDL2, zlib e libpng
controllandone lo SHA-256, le compila e prepara `ami68x-windows.zip`), e il
workflow `.github/workflows/windows.yml` lo esegue su GitHub: quando si
pubblica una Release, lo zip compilato dal suo tag le viene allegato.

Scaricabile da: https://github.com/secur-hub/ami68x/releases/latest

`PNG_WIN`, facoltativo, è la cartella dove sono installate zlib e libpng
compilate con mingw (per le immagini PNG dei datatypes). Il risultato usa solo
DLL di sistema di Windows.

### Su macOS (Apple Silicon e Intel)

Il JIT scrive codice x86-64, quindi anche su macOS `ami68x` è un binario
x86-64: sui Mac Intel gira direttamente, sui Mac con Apple Silicon (M1, M2,
M3, M4...) attraverso Rosetta 2, che traduce a sua volta il codice prodotto
dal JIT. Anche così è molto più veloce dell'interprete puro sul lato ARM
(qui l'interprete è circa 13 volte più lento del JIT). Un backend ARM64 nativo
è il prossimo passo, anche perché Apple ha annunciato che Rosetta 2 resterà
completo solo fino a macOS 27.

```sh
xattr -dr com.apple.quarantine ami68x-macos     # il binario non è firmato
softwareupdate --install-rosetta --agree-to-license   # se Rosetta manca
./ami68x -M DH0=wb31.hdf DH0:
```

`tools/build-macos.sh` (su un Mac, con gli strumenti a riga di comando di
Xcode e cmake) scarica SDL2 e libpng controllandone lo SHA-256, le compila
statiche per x86-64 e prepara `ami68x-macos.zip`; serve macOS 10.15 o
successivo. Il workflow `.github/workflows/macos.yml` lo esegue su un runner
Intel di GitHub, compila con vbcc i programmi di prova e fa girare la suite
grafica, e allega lo zip alle Release. (Prima usava un runner Apple Silicon,
con i test sotto Rosetta, ma spesso restava in coda finché GitHub non annullava
la build.)

Provato sotto wine: i test della CPU (JIT e interprete), i benchmark con gli
stessi risultati di Linux, la suite di `tests/run_gui.sh` (con
`AMI68X=ami68x.exe`, vbcc compreso) e il Workbench 3.1 da ADF.

Esempio: il compilatore vbcc di Aminet che compila un normale programma C con
`printf` (header e libreria dal pacchetto `vbcc_target_m68k-amiga`):

```
$ T=vbcc_target_m68k-amigaos/targets/m68k-amigaos
$ ami68x -A vbcc=vbcc_bin_amigaos68k -A vincludeos3=$T/include -A vlibos3=$T/lib \
         vbcc_bin_amigaos68k/bin/vc ciao.c -lmieee -o ciao
$ ami68x ciao uno "due parole"
Ciao da un programma C compilato da vbcc, eseguito da ami68x!
argc = 3, argv[0] = "ciao", argv[1] = "uno", argv[2] = "due parole"
...
```

Con `-v`, `vc` mostra le fasi che lancia come processi figli:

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

Esempio con il tracing:

```
$ ./ami68x -t tests/bin/hello
[exec.library] OpenLibrary(libName="dos.library", version=$25)
[exec.library]   = $40000f30
[dos.library] PutStr(str="Hello from the 68k! Running on Intel without emulating an Am")
...
```

## Test

| Test | Cosa verifica | Risultato |
|---|---|---|
| `tests/difftest.py` | singole istruzioni casuali, core 68k contro **Musashi** (pacchetto `machine68k`) | 15.000+ istruzioni identiche, ~3.700 eccezioni coincidenti; le uniche differenze sono bug noti di Musashi (bitfield larghi 32 bit su 5 byte, PACK/UNPK in memoria) |
| `tests/jittest` | blocchi casuali, **JIT contro interprete**; con `JITTEST_LOOP=1` i blocchi diventano cicli chiusi da `DBRA` (registri promossi) | 264.378 blocchi (848.040 istruzioni) e 35.000 cicli, 0 differenze |
| `tests/amiga/selftest.c` | 67 controlli: aritmetica a 32 e 64 bit, bitfield, RawDoFmt, memoria e pool, file e lock, ExNext, MatchFirst, ReadArgs, codice automodificante, librerie matematiche, segnali, variabili, processi figli (redirezione, `Exit()`, `Delete`, comando inesistente) | 67/67, compilato per 68000 e per 68020 |
| `tests/amiga/fputest.c` | codice FPU 68881 generato da GCC | 9/9 |
| `tests/unix/mmu.S` | un piccolo kernel di prova per la modalità NetBSD: MMU, errori di bus e ripartenza, PTEST, modo utente, MOVES, FSAVE, STOP | 37/37 |
| `tests/amiga/bench.c` | sieve, CRC32, quicksort, matmul, stringhe | checksum identici a Python, a vamos/Musashi e al nativo x86-64 |
| **vbcc 0.9h + vasm 1.9 + vlink 0.17** (Aminet, `dev/c/vbcc_bin_amigaos68k`) | il frontend `vc` lancia da sé, come processi figli, compilatore, assembler e linker e cancella i temporanei; l'eseguibile prodotto gira sotto ami68x | output identico a quello calcolato in Python; l'intera compilazione richiede circa 35 ms |
| **vbcc + libreria C** (Aminet, `dev/c/vbcc_target_m68k-amiga`) | un normale programma C con `printf`, `malloc`, `qsort`, `sprintf`, `fopen`/`fgets`, `argv` e `double` (via `-lmieee`) compilato da `vc` per 68000 | output corretto; i calcoli in virgola mobile passano da `mathieeedoubbas`/`mathieeedoubtrans`, cioè dalla `libm` nativa |
| **WHDLoad** (`tests/run_whd.sh`, in `make check`) | la suite QA di WHDLoad (scaricata al momento del test, non nel repository) e gli Slave di prova di `tests/whd/` (CPU, chip, copper, AGA, NTSC, 31 kHz, audio, CD32, kickemu, stati salvati, patch list, Turbo e Turbo automatico, colori fermi, filtri e formato), controllati sui fotogrammi e sul WAV | 324/324 prove QA; 176 controlli |
| **LhA 2.15** (Aminet, `util/arc/lha_68k`) | binario Amiga originale: crea, elenca, verifica ed estrae archivi | archivi letti correttamente dal `lha` di Linux, file identici byte per byte; 290 KB compressi in 63 ms |

```sh
make test-programs   # compila i programmi Amiga di prova (gcc-m68k-linux-gnu, pyelftools)
make check           # li esegue con il JIT e con l'interprete, più il lettore LhA
                     # (archivi di ogni metodo e livello scritti da tools/gen_lha.py)
make difftest        # CPU contro Musashi e JIT contro interprete
```

I programmi di prova sono compilati con `m68k-linux-gnu-gcc` e convertiti nel
formato hunk da `tools/elf2hunk.py`, senza bisogno di toolchain Amiga.

## Prestazioni

Il benchmark `tests/amiga/bench.c` (tempo totale, il migliore di 3, startup incluso
di circa 2,5 ms):

| | codice 68000 | codice 68020 |
|---|---:|---:|
| vamos (CPU Musashi in C + OS in Python) | 2457 ms | 1302 ms |
| ami68x, solo interprete (`-i`) | 1128 ms | 633 ms |
| **ami68x, JIT** | **112 ms** | **74 ms** |
| stesso C compilato nativo x86-64 `gcc -O2` | — | 25 ms |

Il JIT è circa 20 volte più veloce di Musashi e circa 3 volte più lento del
codice nativo ottimizzato.

Il benchmark `tests/amiga/benchflow.c` misura il codice che salta di continuo
fra blocchi diversi (diramazioni dentro un ciclo, una chiamata a funzione per
iterazione, un ciclo con due `if`/`else`): lì tenere i registri nei registri
x86 anche fra un blocco e l'altro conta molto.

| `benchflow` | codice 68000 | codice 68020 |
|---|---:|---:|
| registri nei registri x86 solo dentro il blocco | 319 ms | 285 ms |
| **registri tenuti anche fra i blocchi** | **214 ms** | **178 ms** |

Sui programmi reali conta anche il sistema: la
compilazione completa di un programma GadTools con vbcc (frontend,
compilatore, assembler e linker come processi figli) richiede circa 150 ms.
Un profilo con callgrind aveva mostrato che un terzo del tempo andava
nell'allocatore della memoria guest e un altro terzo in `MOVEM` eseguita dal
gestore C: ora l'allocatore ha liste rapide per dimensione e `MOVEM` è
tradotta inline.

## Limiti attuali

* **Interfaccia grafica parziale:** solo font bitmap (niente font scalabili/outline); gli hook
  `FilterFunc`/`HookFunc`/`IntuiMsgFunc` di ASL vengono ignorati; dei layer creati dal programma c'è quanto
  serve a disegnarci, spostarli e toglierli (niente backing store dei layer
  smart refresh né SuperBitMap su layer fatti a mano).
* **Multitasking cooperativo:** i task cambiano solo dentro le chiamate al
  sistema, quindi un ciclo di puro calcolo che non chiama mai il sistema non
  cede il processore. Le priorità valgono come su exec: va avanti il task
  pronto di priorità più alta (a turno tra pari), e un `Signal()` o un
  messaggio che sveglia un task più importante lo fa partire alla chiamata
  di sistema successiva. Se
  tutti i task aspettano segnali che nessuno può inviare, ami68x lo segnala
  come errore.
* **Suono:** fuori dal modo WHDLoad niente accesso diretto a Paula
  (registri `$DFF0A0`...) né registrazione; gli hook AHI e i messaggi di audio.device arrivano quando il
  programma chiama il sistema, quindi un programma che calcola senza mai
  chiamarlo li riceve in ritardo. I datatypes non salvano (`SaveDTObjectA`),
  niente animazioni né testo.
* Gli script della shell non hanno `Alias`, `Ask` interattivo né le pipe;
  il `C:Execute` originale chiede una CLI della ROM, quindi gli script
  passano per l'interprete nativo.
* `workbench.library` e `icon.library` di AmigaOS 3.1 stanno nella ROM
  Kickstart, non sui dischetti: di serie ami68x usa le sue; quelle da disco
  girano con `-L`. I GEL mostrano solo i Bob (niente sprite hardware
  né collisioni).
* FPU in doppia precisione IEEE invece che a 80 bit.
* I giochi e le demo che accedono direttamente all'hardware girano se sono
  installati con WHDLoad (`--whdload`, vedi "Giochi e demo WHDLoad"): lì i
  chip sono tutti emulati, con l'interprete e i cicli del 68000. Quelli che
  partono da un dischetto di boot senza WHDLoad no: ami68x lo riconosce e
  lo dice. Fuori dal modo WHDLoad dei chip custom ci sono i registri e il
  blitter (per programmi come Deluxe Paint IV), dei CIA quello che serve ai
  giochi del Workbench, non il copper, gli sprite né Paula. Per i
  programmi che lo controllano ami68x si presenta come una macchina senza
  chip custom (c'è la `draco.resource`, come sul DraCo).

## Prossimi passi

1. Backend ARM64 nativo, per macOS Apple Silicon (oggi via Rosetta 2) e
   Raspberry Pi.
2. CIA e Paula minimi, per i lettori di moduli come HippoPlayer.
3. WHDLoad: più giochi e demo provati (quello che c'è già è in "Giochi e
   demo WHDLoad" e in [WHDLOAD.md](WHDLOAD.md)); più posti per gli stati
   salvati.

## Struttura

```
src/cpu.c, fpu.inc   decoder e handler 68000/68020/68881
src/translate.c      cache dei blocchi, codice automodificante, dispatcher
src/jit_x64.c        backend x86-64
src/mem.[ch]         spazio di indirizzamento guest
src/os*.c            exec, dos, utility, math, timer: AmigaOS nativo
src/os_task.c        multitasking: task exec su coroutine, scheduler, timer
src/dos_handler.inc  handler AmigaDOS da disco: mount, DosList, pacchetti
src/adffs.inc        filesystem OFS/FFS per immagini ADF/HDF (anche RDB)
src/win32.c, src/win/ Windows: compat.h (POSIX su Win32), mmap/fiber/eccezioni
src/hunk.c           loader degli eseguibili (LoadSeg)
src/gfx.c            graphics.library: disegno su canvas o BitMap planari
src/intuition.c      intuition.library: schermi, finestre, IDCMP, gadget
src/gadtools.inc     gadtools.library: gadget e menu
src/boopsi.inc       BOOPSI: classi, oggetti, classi di sistema
src/asl.inc          asl.library: requester di file, font e modo schermo
src/console.inc      finestre console CON:/RAW:
src/rtg.inc          cybergraphics.library: modi RTG, pixel array, bitmap chunky
src/audio.c          mixer, audio.device, ahi.device
src/iffparse.c       iffparse.library
src/datatypes.inc    datatypes.library: classi picture, sound e text
src/amigaguide.inc   documenti AmigaGuide (amigaguide.datatype)
src/colorwheel.inc   colorwheel.gadget e gradientslider.gadget
src/dtformats.c      decodifica di ILBM, PNG, GIF, BMP, 8SVX, WAV
src/lha.c            lettura degli archivi LhA (i set di icone di Aminet)
src/whd_slave.c      WHDLoad: lettura e controllo degli Slave (--whdinfo)
src/whd_resload.c    WHDLoad: modo --whdload, memoria, torre resload, Control
src/whd_files.c      WHDLoad: funzioni resload sui file
src/whd_patch.c      WHDLoad: Patch, PatchSeg e Relocate
src/whd_cpu.c        WHDLoad: eccezioni, interrupt, access fault, FullChip, Protect*
src/whd_chips.c      WHDLoad: orologio, VBL, CIA, tastiera
src/whd_display.c    WHDLoad: copper, bitplane, sprite, finestra, AGA
src/whd_paula.c      WHDLoad: audio DMA della Paula, ADKCON, filtro
src/whd_input.c      WHDLoad: joystick, gamepad e mouse
src/whd_state.c      WHDLoad: lo stato del gioco salvato e caricato, i sei slot
src/whd_panel.c      WHDLoad: il pannello degli stati e la domanda all'avvio
src/decrunch.c       WHDLoad: decompressori RNC, Imploder, TPWM, Crunch-Mania
src/whd_vfs.c        WHDLoad: Data= come archivio LhA o Zip (deflate)
src/whd_kick.c       WHDLoad: kickemu, il Kickstart dell'utente all'indirizzo della ROM
src/unix_cpu.c       NetBSD: 68030 con MMU (cpu.c compilato una seconda volta), errori di bus
src/unix_mmu.inc     NetBSD: PMOVE, PTEST, PFLUSH, MOVES
src/unix_hw.c        NetBSD: chip, orologio, seriale, IDE, caricatore del kernel
src/unix_disp.c      NetBSD: schermo, tastiera e mouse (-g)
src/chip_custom.c    chip custom: registri a $DFF000 (fault MMIO) e blitter
src/chip_host.c      CIA, JOYxDAT e POTGOR fuori da WHDLoad, sull'input dell'host
src/lowlevel.c       lowlevel.library nativa (ReadJoyPort, GetKey, ElapsedTime)
src/cputime.c        cicli 68000 delle istruzioni (l'orologio del modo WHDLoad)
src/display_sdl.c    finestre native, input e message box con SDL2
src/hd_scale.c       il filtro HD dei giochi WHDLoad
src/gpu_d3d11.c      il filtro Ultra (Windows, Direct3D 11); i passi in src/ultra,
                     compilati da tools/ultra-shaders.py
src/font8x8.c        font 8x8 (generato da tools/gen_font.py)
src/app_icon.inc     il logo 48x48 per le finestre (da tools/gen_logo.py, che fa
                     anche dist/windows/ami68x.ico, l'icona di ami68x.exe)
src/lvo_tables.c     tabelle di salto generate dai file .fd
libs/                workbench.library 40.5 di Cloanto (download gratuito, non di ami68x)
tools/               gen_lvo.py, elf2hunk.py, mkadf.py (crea ADF/HDF), gen_lha.py (archivi LhA
                     per i test), gen_icon.py, get-wblib.sh
                     (scarica la workbench.library di Cloanto); tools/fd: .fd assenti da amitools
tests/               difftest.py, jittest.c, cputest.c, programmi Amiga di prova
```
