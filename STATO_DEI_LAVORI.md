# Stato dei lavori di ami68x

[English](STATO_DEI_LAVORI.en.md)

Questo documento serve a passare il progetto a una nuova sessione di lavoro
(un'altra persona o un altro assistente) che riceve **solo l'accesso a Git**.
Raccoglie le regole, il metodo, la storia e i lavori in sospeso, come se il
proprietario del progetto li spiegasse di persona. Leggilo tutto prima di
toccare qualcosa.

Ultimo aggiornamento: 23 dicembre 2026, con risoluzione, slot degli
stati, MagicMenu e filtro Ultra (§7.3, §7.19, §7.20, §7.22).
Tutte le versioni fino alla v0.2.39 sono pubblicate: le prossime correzioni
vanno nella v0.2.40.

**Due sessioni lavorano in parallelo: prima di cominciare leggi il §11.**

---

## 1. Chi è l'utente e come si lavora con lui

- Il proprietario scrive **in italiano**, spesso dall'iPhone: messaggi brevi,
  a volte con errori di battitura e con foto o video dello schermo. Rispondi
  **sempre in italiano**, in modo chiaro e senza gergo inutile.
- Usa **Windows 11** (un portatile Acer Aspire, non velocissimo), ha WinRAR e
  la cartella utente è `C:\Users\ffara`. Prova i giochi WHDLoad e il
  Workbench con gli zip delle Release.
- Segnala bug con frasi tipo «non si vede il personaggio», «la musica
  rallenta», «il pulsante destro non va». Il metodo è sempre:
  riprodurre il problema, trovare la causa vera (con misure e tracce), fare
  una correzione **generale** (che valga per tutti i giochi che fanno la
  stessa cosa, non un trucco per un solo gioco), verificare, scrivere i test
  se possibile, aggiornare documentazione e note di rilascio, fare commit e
  push, dare il link per pubblicare la release.
- Nelle risposte di' sempre con onestà cosa hai verificato e cosa no (per
  esempio «la versione Windows è compilata ma non l'ho provata»).
- Domanda ricorrente dell'utente: «le migliorie per un gioco valgono anche per
  gli altri?». La risposta deve poter essere sì: le correzioni vanno
  nell'emulazione dell'hardware, non in casi speciali. Le eccezioni per
  singolo gioco stanno solo nella lista dei giochi noti (vedi §8.6).

## 2. Regole che non si discutono

### 2.1 Autore dei commit

- Ogni commit va fatto così (nome e indirizzo scelti dal proprietario per il
  progetto):

  ```
  git -c user.name="Fabrizio Faraone" -c user.email="developer@securlav.it" commit -q -F msg.txt
  git push -q origin master
  ```

- **Niente** righe `Co-Authored-By`, `Claude-Session` o simili, e **nessuna
  menzione di Claude, Anthropic o di un assistente** nei commit, nel codice,
  nei documenti, nelle release.
- Si lavora direttamente su `master`, con push dopo ogni commit.
- Messaggio di commit **bilingue**: prima l'italiano (titolo + corpo), poi una
  riga `--- English ---`, poi la stessa cosa in inglese. Esempio:

  ```
  WHDLoad: gli sprite riaccesi dal copper a metà quadro (la rana di Superfrog)

  Una scrittura di SPRxPOS/CTL riarma lo sprite: ...

  --- English ---

  WHDLoad: sprites re-armed by the copper mid-frame (Superfrog's frog)

  A write to SPRxPOS/CTL re-arms the sprite: ...
  ```

- Non mettere mai indirizzi email personali dell'utente in richieste a
  servizi esterni.

### 2.2 Documentazione sempre in due lingue

Ogni documento esiste in italiano e in inglese: `README.md` + `README.en.md`,
`WHDLOAD.md` + `WHDLOAD.en.md`, questo file + `STATO_DEI_LAVORI.en.md`; negli
zip `LEGGIMI.txt` + `README.txt`. `RELEASES.md` ha in ogni sezione
`### Italiano` e `### English`. I messaggi che ami68x mostra all'utente
seguono la lingua del sistema (`host_italian()` in `src/util.c`).

### 2.3 Licenze e cose che NON vanno nel repository

- **Kickstart ROM**: sono dell'utente. ami68x non deve mai contenerne,
  scaricarne o distribuirne. L'utente le mette in `Devs/Kickstarts` (o le
  indica con `AMI68X_KICKSTARTS`); su Windows anche in
  `%USERPROFILE%\.ami68x\Kickstarts`.
- **AmigaOS 3.1 / dischetti Workbench ed Extras** (commerciali, Cloanto): mai
  nel repository, mai HDF fatti con essi. `tools/crea-hdf-wb31.py` costruisce
  l'HDF dai dischetti dell'utente, sul suo PC. Un HDF con AmigaOS dentro non
  si pubblica mai.
- **workbench.library 40.5**: scaricabile gratis da Cloanto
  (`tools/get-wblib.sh`), ma i diritti restano di Cloanto: non scrivere mai
  che è «liberamente ridistribuibile».
- **WHDLoad**: il nucleo è «All rights reserved». Non si esegue e non si
  distribuisce il binario di WHDLoad; ami68x reimplementa il suo ruolo
  (resload). I file di sviluppo di WHDLoad (include, DEV, suite QA) **non**
  vanno nel repository: i test li scaricano in `tests/aminet/` (in
  `.gitignore`).
- **Slave e dati dei giochi/demo**: solo in locale per i test, mai nel
  repository. Gli **screenshot dei giochi** invece si possono mettere in
  `docs/`.
- **WDelta/WPatch**: non copiare il loro codice; eseguire i loro binari è
  stato negato: non riprovarci.
- **WinUAE** (GPL): solo come riferimento di lettura, mai copiarne codice. Il
  filtro HD è ispirato all'idea di xBR ma scritto da zero.
- **NewIcons 4.6**: scaricato al momento della build con controllo SHA, mai
  committato. **StandardGlowIcons** e altri set di icone o utilità di terzi:
  **non si ridistribuiscono** (il readme di StandardGlowIcons non dà il
  permesso); ami68x offre solo di scaricarli da Aminet sul PC dell'utente.
- **Personal Paint**, **Deluxe Paint IV**, l'ADF di ABasiC: solo in locale,
  niente file né screenshot nel repository.
- Nessun file `.RTB`.
- Il codice dei decompressori derivato da *ancient* ha una nota BSD che deve
  restare in `src/decrunch.c` e in `dist/NOTICES.txt`.

### 2.4 Release

- **Vietato creare, modificare o cancellare le Release di GitHub tramite
  API.** Le pubblica l'utente a mano. Sono permesse solo letture, per esempio:

  ```
  gh api repos/secur-hub/ami68x/releases/tags/v0.2.31 --jq .published_at
  ```

- Quando la release è pubblicata, i workflow `.github/workflows/windows.yml`
  e `macos.yml` costruiscono e allegano da soli `ami68x-windows.zip` e
  `ami68x-macos.zip`.
- All'utente si dà un **link precompilato**, intero e scritto nel messaggio,
  da aprire dal PC:

  ```
  https://github.com/secur-hub/ami68x/releases/new?tag=vX.Y.Z&target=master&title=ami68x%20vX.Y.Z&body=<testo URL-encoded>
  ```

  Il `body` è il testo della sezione `## vX.Y.Z` di `RELEASES.md` (dalla riga
  dopo il titolo fino alla sezione precedente), codificato per URL. Basta un
  piccolo script Python con `urllib.parse.quote`.
- **Prima di dare il link controlla sempre se il tag è già pubblicato.** Se
  sì, le nuove correzioni vanno in una **nuova** sezione (`vX.Y.Z+1`) in cima
  a `RELEASES.md`. È successo più volte che l'utente pubblicasse mentre si
  lavorava.
- Ogni sezione di `RELEASES.md` ha questa forma:

  ```
  ## v0.2.31

  ### Italiano

  Correzioni:
  - WHDLoad: **...**. Spiegazione per l'utente.

  Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

  ### English

  Fixes:
  - ...

  Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically
  ```

- Stato attuale: pubblicate fino alla **v0.2.39**. Le prossime correzioni vanno
  nella sezione **v0.2.40** di `RELEASES.md`.
- Se una release resta senza zip, guarda i workflow in Actions: la causa
  più probabile è un servizio esterno (vedi §7.8). Rilanciarli («Re-run failed
  jobs») lo fa l'utente, perché allega file alla release.

## 3. Cos'è ami68x

Un traduttore «alla Rosetta» per eseguire programmi Amiga 68k su PC x86-64
(Linux, Windows, macOS Intel e Apple Silicon via Rosetta 2):

- **CPU**: interprete 68000/68020/68030 con FPU + **JIT x86-64** (traduzione a
  blocchi, liveness dei flag, concatenazione dei blocchi, IBTC, registri 68k
  tenuti nei registri dell'host anche fra i blocchi, rilevamento del codice
  auto-modificante).
- **AmigaOS in HLE** (riscritto in C, nessuna ROM): exec (task su coroutine,
  priorità, prelazione), dos (anche handler da disco, pacchetti), intuition,
  graphics, layers, gadtools, asl, BOOPSI con le classi di sistema, icon,
  workbench, diskfont, console, iffparse, datatypes, audio.device/ahi.device,
  reqtools, colorwheel/gradientslider, cybergraphics (RTG), locale, lowlevel,
  amigaguide.datatype nativo. Gira MUI 3.8 con le sue demo.
- **Dischi**: ADF/HDF con filesystem OFS/FFS nativo, avvio di un disco intero
  (Startup-Sequence con interprete di script nativo). Workbench 3.1 vero da
  disco (workbench.library 40.5 di Cloanto), IPrefs, ScreenMode, sfondi,
  GlowIcons/NewIcons in true color.
- **Finestre**: ogni finestra Amiga è una finestra SDL2 senza cornice sul
  desktop del PC; il Workbench è il desktop; menu in cima allo schermo.
- **Modo WHDLoad** (`--whdload`): emula un Amiga 500/1200 a livello di chip
  (Agnus/Alice, Denise/Lisa, Paula, CIA, copper, blitter, sprite, AGA) per far
  girare giochi e demo con gli **Slave WHDLoad**, senza il binario di WHDLoad.
  Dettagli in `WHDLOAD.md`.
- **Launcher / Impostazioni** (`src/launcher.c`): finestra grafica per
  scegliere il Workbench (HDF), le opzioni, le associazioni dei file su
  Windows (.adf .hdf .slave .lha), il set di icone.

## 4. Struttura del repository

- `src/` – tutto il codice C. I principali:
  - CPU: `cpu.c`, `cpu.h`, `fpu.inc`, `translate.c`, `jit_x64.c`, `cputime.c`.
  - Memoria e avvio: `mem.c`, `hunk.c`, `main.c` (opzioni, assegnazioni,
    gestione dei segnali/eccezioni per gli accessi ai chip, `os_shutdown`,
    `os_restart`).
  - Sistema operativo: `os*.c`, `intuition.c`, `gfx.c`, `*.inc` (librerie),
    `lowlevel.c`, `iffparse.c`, `dtformats.c`, `audio.c`, `lha.c`,
    `decrunch.c`.
  - Chip (anche fuori da WHDLoad): `chip_custom.c`, `chip_host.c`, `chip.h`.
  - Display: `display_sdl.c` (finestre, filtri, toolbar, message box),
    `display_none.c`, `display.h`, `hd_scale.c/.h` (filtro HD),
    `gpu_d3d11.c`, `gpu.h`, `src/ultra/` (filtro Ultra, solo Windows).
  - WHDLoad: `whd.h`, `whd_cpu.c` (CPU come la lascia WHDLoad, eccezioni,
    pagine protette), `whd_chips.c` (orologio emulato, frame, CIA, Turbo,
    statistiche), `whd_display.c` (copper, bitplane, sprite, Denise/Lisa,
    finestra e toolbar), `whd_paula.c` (audio), `whd_input.c` (joystick,
    mouse, joypad CD32, tastiera), `whd_resload.c` (funzioni resload,
    opzioni, giochi noti), `whd_files.c`, `whd_vfs.c` (Data= come archivio
    LhA/Zip), `whd_kick.c` (kickemu con il Kickstart dell'utente),
    `whd_patch.c`, `whd_slave.c`, `whd_state.c` (salvataggi di stato).
  - NetBSD: `unix.h`, `unix_cpu.c`, `unix_mmu.inc`, `unix_hw.c`,
    `unix_disp.c` (§7.16).
  - Windows: `win32.c`, `src/win/`.
  - `launcher.c` – finestra Impostazioni e scelte del Workbench.
- `tests/` – `run_all.sh`, `run_whd.sh` (test WHDLoad scritti in assembler in
  `tests/whd/*.s`), `run_lha.sh`, `run_gui.sh`, `cputest.c` (confronto
  differenziale con Musashi), `jittest.c`, `lhatest.c`, programmi Amiga di
  prova in `tests/amiga/`, toolchain vbcc in `tests/vbcc`.
- `tools/` – `build-windows.sh`, `build-macos.sh`, `get-wblib.sh`,
  `crea-hdf-wb31.py`, ecc.
- `dist/` – file degli zip (LEGGIMI/README, NOTICES.txt, logo, macos,
  windows).
- `docs/` – screenshot usati nei README (anche dei giochi).
- `libs/` – workbench.library 40.5 (scaricata da Cloanto).
- `README.md/.en.md`, `WHDLOAD.md/.en.md`, `RELEASES.md`, questo file.

## 5. Compilare e provare

- Linux: `make -j8` → `./ami68x`. Dipendenze: SDL2, libpng, gcc.
- Test: `make check` (deve finire con codice 0; circa 190 controlli ok, suite
  QA WHDLoad 324 ok). Il test «display pace 100 Hz» può fallire se la
  macchina è carica: rilancialo da solo.
- Windows (cross-compilazione con mingw-w64):
  `make clean && make WIN=1 SDL2_WIN=<SDL2-2.30.x/x86_64-w64-mingw32> PNG_WIN=<prefisso libpng> -j8`
  produce `ami68x.exe` (senza console) e `ami68x.com` (per il Prompt dei
  comandi; serve `ami68x.exe` nella stessa cartella). Poi `make clean && make`
  per tornare alla build Linux. Il workflow `windows.yml` usa
  `tools/build-windows.sh`.
- Con Wine si può provare l'exe:
  `WINEDEBUG=-all wine64 ami68x.exe ...`.
- macOS: `tools/build-macos.sh` (workflow su runner Intel).

### 5.1 Variabili per i test WHDLoad (senza finestra, automatici)

- `AMI68X_KICKSTARTS=<cartella>` – dove sono le ROM dell'utente.
- `AMI68X_WHDFAST=1` – non aspetta il tempo reale.
- `AMI68X_WHDNODISP=1` – nessuna finestra.
- `AMI68X_AUDIO=none` – niente audio; `AMI68X_WHDWAV=file.wav` registra.
- `AMI68X_WHDKEYS="quadro:hex,..."` – tasti (`$59` = F10, esce).
- `AMI68X_WHDJOY="quadro:hexbits,..."` – joystick: DJ_RIGHT 1, LEFT 2, DOWN 4,
  UP 8, FIRE 0x10, FIRE2 0x20, PLAY 0x40, ..., PAD 0x8000.
- `AMI68X_WHDMOUSE="quadro:dx/dy/pulsanti,..."` – mouse (pulsanti: 1
  sinistro, 2 destro, 4 centrale).
- `AMI68X_WHDSHOT="quadro:file.bmp,..."` – screenshot.
- `AMI68X_WHDSTATS=1` – statistiche alla fine (lavoro dell'host per quadro,
  quadri in ritardo, CPU, audio).
- `AMI68X_WHDBOX=1` – ogni cambio della parte di quadro mostrata con i formati
  pieno e zoom (su Windows finisce in `whdload.log`).
- `AMI68X_WHDTRACE=1` – traccia.
- Per le prove «vere» con finestra su Linux senza schermo: `Xvfb :78 -screen 0
  1920x1080x24 &` e `DISPLAY=:78`; screenshot con `import -window root`.

Esempio:

```
AMI68X_KICKSTARTS=~/Kickstarts AMI68X_WHDFAST=1 AMI68X_WHDNODISP=1 AMI68X_AUDIO=none \
AMI68X_WHDSHOT="2000:shot.bmp" AMI68X_WHDKEYS="2010:59" \
./ami68x --whdload Gioco.slave
```

I giochi di prova (Slave e dati) l'utente li fornisce: **non sono nel
repository** e non vanno aggiunti.

## 6. Storia del lavoro (in ordine)

Il `git log` (oltre 150 commit, messaggi bilingui) è la fonte completa. In
sintesi:

1. **Nucleo**: traduttore 68k a blocchi, loader hunk, exec/dos/utility/math,
   test differenziali contro Musashi, programmi compilati con vbcc, binari
   di Aminet (LhA).
2. **JIT x86-64** nativo e via via più veloce.
3. **Intuition e graphics su SDL2**, menu, GadTools, asl, BOOPSI, font,
   multitasking, console, RTG, audio, datatypes, MUI 3.8, reqtools.
4. **ADF/HDF** con OFS/FFS, comandi di AmigaOS 3.1 da dischetto, Workbench
   3.1 vero, finestre senza cornice, menu in cima, icone a colori, IPrefs,
   sfondi, Personal Paint, temi di icone, avvio di un disco intero.
5. **Windows** (exe, workflow, associazioni dei file) e **macOS**.
6. **WHDLoad**, a tappe M2–M8: resload, decompressori, CPU come WHDLoad,
   custom chip + CIA, copper/bitplane/sprite, blitter/Paula/joystick, primi
   giochi; poi Data= come archivio, AGA, kickemu, resload_Delta, NTSC, modi
   31 kHz, joypad CD32, memoria ombra, scorrimento fluido (vsync, 50 Hz),
   stati salvati, toolbar, Turbo e Turbo automatico, SteadyColors, filtri
   (CRT, morbido, liscio, nitido, **super** di base, **HD**), formato (immagine
   piena di base).
7. **Launcher**: finestra Impostazioni, doppio clic su .adf/.hdf/.slave/.lha,
   errori in finestra di dialogo, niente console visibile all'avvio dei
   giochi.
8. Correzioni per giochi segnalati dall'utente: The Settlers (colori e audio,
   scritture tardive del copper), Flashback (audio nel gioco), Monkey Island
   (sfondi, ExpMem), Cannon Fodder CD32, North & South (puntatore), Oscar AGA
   (fascia a sinistra, BPLCON1; deve restare a velocità A500), Zool AGA
   (Turbo ×4 tramite la lista dei giochi noti), Another World (ok), Addams
   Family (tastiera come joystick).

## 7. Le ultime sessioni nel dettaglio (v0.2.26 – v0.2.40)

### 7.1 Super Street Fighter II Turbo: fire non confermava il personaggio (v0.2.26)

Il gioco legge solo il protocollo del joypad CD32. Ora la porta 1 risponde
**sempre** come joypad CD32 quando POTGO mette OUTRX=1 e DATRX=0 (tolta la
condizione `DJ_PAD` in `whd_input_potgo`). Fire = rosso, FIRE2 = blu.
ReadJoyPort continua a dire JOYSTK salvo con DJ_PAD. Lettura di PRA della
CIA-A: un tasto premuto tira il pin a massa anche se pilotato alto, tranne il
bit 7 mentre il pad sta scorrendo
(`v &= ~(g_whd.fire & (whd_input_pad_shift() ? 0x40 : 0xC0))` in
`whd_chips.c`). Test `tests/whd/cd32pad.s` aggiornato.

### 7.2 Filtro HD (v0.2.27, poi migliorato)

`src/hd_scale.c`: ricostruzione dei contorni 4× in stile xBR, scritta da
zero. Distanza pesata in YUV (dy·48 + du·7 + dv·6), regola d'angolo con
confronto «lungo/attraverso», linee a 45°, piatte e ripide, copertura
antialias con tabelle `cov[4][16]`, prima «fusione» del retino (dithering)
come nel filtro super. `DISP_HD = 5` in `display.h`; `hd_make` in
`display_sdl.c` crea una texture 4× che la GPU scala linearmente. Nomi e
ordine dei filtri in `launcher.c`, `whd_resload.c` (`filter_names[6]`),
`whd_display.c` (ciclo dei filtri sulla toolbar). Opzione `Filter=HD`.

- v0.2.29: lavoro diviso su più core (pool pthread di core−1, massimo 8
  fasce; il chiamante fa la fascia 0); immagine identica.
- v0.2.31: **solo le righe che cambiano**. `hd_scale(a, w, h, o, work, y0,
  y1)` rifà solo le righe y0..y1; `hd_make` confronta il quadro con il
  precedente, trova la fascia cambiata (allargata di 4 righe) e aggiorna solo
  quella parte della texture. Si rifà tutto se un altro filtro ha disegnato
  nel frattempo (`hd_stale`) o se cambiano dimensioni/buffer. Verificato con
  un programma di prova che il risultato parziale è identico byte per byte
  al calcolo completo. In The Settlers: 54% di un core invece del 92%.

### 7.3 Risoluzione del Workbench da ScreenMode (v0.2.28, rifatta nella v0.2.39)

Il Workbench è il desktop del PC: la risoluzione scelta in ScreenMode decide
quanto è grande un pixel Amiga (`g_disp_scale`, un `double` in 64esimi).
`wb_screen_size(w,h)` in `intuition.c`, chiamata da SetIPrefs (tipo 1). Regola:
la scala più grande con cui colonne e righe scelte stanno tutte nel desktop,
con almeno 640 colonne e mai sotto 1; se supera di meno dell'8% un intero,
quell'intero. Su 1920x1080: 640x256 → 3, 640x480 → 2,25, 640x512 → 2, 800x600
→ 1,8, 1024x768 → 1,4.

L'utente (23/12): «faccio usa o salva, non aggiorna la risoluzione, neanche
quando riavvio». ScreenMode, i file e la notifica di IPrefs andavano bene. I
guasti: la scala intera e troncata (800x600 dava la predefinita, da 1024 in su
sempre 1); con Windows al 125% il modo video dice 1920 ma le finestre vivevano
in 1536; con finestre aperte non cambiava niente. Ora vale subito: le finestre
aperte si adattano, e `os_restart()` con il suo messaggio non c'è più.
`disp_own_pixels()` mette il solo thread del Workbench nei pixel veri dello
schermo (giochi e Impostazioni no). Fra due pixel Amiga il colore è mescolato
in proporzione (`put_picture`). Con «Normale» ScreenMode passa ~0 e la misura
viene dal modo (`gfx_mode_size`). Prove: `AMI68X_DESKTOP=LxA`, eventi
`desktop` e `hostsnap`, `tests/vbcc/risoluzione.c`.

### 7.4 GlowIcons da Aminet (v0.2.28)

Nel launcher: `glow_path/lha_ok/glow_fetch` scaricano
`https://aminet.net/pix/gicon/StandardGlowIcons.lha` nella cartella
dell'exe (Windows: `URLDownloadToFileA` caricata da urlmon.dll; altrove
`curl`). Controllo: `-lh` all'offset 2 e dimensione > 100000. Il clic
dall'interfaccia e il download su Windows non sono stati provati.

### 7.5 Superfrog: la rana non si vedeva (v0.2.30)

Il gioco riusa gli sprite più in basso: il copper riscrive SPRxPT, SPRxPOS e
SPRxCTL a metà quadro. ami68x considerava «finito» (stato 3) uno sprite spento
in cima e lo ignorava fino al quadro dopo. Correzione in `spr_written`
(`whd_display.c`): una scrittura di POS/CTL rimette lo sprite nello stato 1
(attende il nuovo inizio verticale, con il puntatore com'è). Vale per tutti i
giochi che fanno lo stesso.

### 7.6 The Settlers: pulsante destro (v0.2.31)

Nei test il pulsante destro funziona (tenuto premuto con il mouse che si
muove fa scorrere la mappa; POTGOR DATLY va a 0). Causa probabile del
problema dell'utente: un clic rapido premuto e rilasciato fra due quadri non
veniva mai visto dal gioco. Ora in `whd_input.c` un pulsante premuto resta
premuto almeno un quadro (`mb_new`, `mb_up`, `mb_late`). **Da confermare
con l'utente** (bandierine, edifici). L'utente usa il touchpad e non riesce a tenere il destro
e premere il sinistro (geologi: destro sulla bandierina, poi sinistro): dalla
v0.2.33 il tasto **Menu** tenuto premuto è il pulsante destro (in
`display_sdl.c`, solo nelle finestre dei giochi). Provato: con Menu premuto
e il mouse che si muove, la mappa scorre.

### 7.7 Superfrog: musica dell'intro che rallenta (v0.2.31)

Nell'emulazione la musica va a ritmo costante (contate le accensioni dei
canali audio per tempo emulato). Il problema era il costo per l'host:
l'intro legge VHPOSR circa 2.600 volte a quadro e ogni lettura dal codice
JIT passa per una trappola di accesso alla memoria (SIGSEGV su Linux,
eccezione vettoriale su Windows, più lenta). L'intro costava ~8,5 ms a quadro
contro 5 del gioco. (Correzione del 22/12: nei giochi il JIT è spento, la
trappola veniva dall'interprete; vedi §7.11.) Correzione in `whd_tick` (`whd_chips.c`): se lo stesso
blocco si ripete leggendo il raster (`beam_reads`), è un'attesa; fra due
letture il tempo emulato avanza di un ottavo di riga (`whd_idle(cyc +
g_whd_line_cc / 4)`). Risultato nei primi 1200 quadri: da 5,4 a 3,3 ms medi,
picco da 15 a 7,9 ms. Il passo successivo, togliere la trappola, è nel §7.11.

### 7.8 Release v0.2.32 senza zip: Aminet giù durante la build

I workflow scaricano NewIcons46.lha da Aminet; quel giorno Aminet rispondeva
503 e interrompeva il download, e la build si fermava (il codice compilava).
Ora `tools/fetch-newicons.sh` prova 5 mirror (anche http: l'archivio è
controllato con lo SHA-256) in 4 giri a un minuto di distanza, e i workflow
tengono l'archivio nella cache di Actions (`actions/cache`, chiave
`newicons46-143250aa`). L'utente ha rilanciato a mano la build fallita e la
v0.2.32 ha avuto i suoi zip.

### 7.9 Amiga Unix (AMIX): non si può (risposta data all'utente)

L'utente ha provato un HDF di avvio di AMIX 1.1.4 per la scheda Z3660 (RDB
con una partizione AMIXBOOT, la Startup-Sequence lancia `BOOT/amix-cdboot`,
che carica il kernel da `BOOT/K30` o `BOOT/K46`). AMIX prende il controllo
della macchina: servono la MMU del 68030/68040, l'hardware completo (SCSI,
grafica della Z3660) e nessun AmigaOS sotto. ami68x non emula né la MMU né
una macchina intera, quindi non è fattibile senza scrivere un altro
emulatore. Consigliato WinUAE (A3000 con MMU e SCSI, AMIX 2.1) o la Z3660
vera. AMIX è software Commodore: non va nel repository. Non riaprire la
questione a meno che l'utente lo chieda esplicitamente.

Dalla v0.2.36 la MMU c'è, ma solo nella modalità NetBSD (§7.16): per AMIX
mancherebbe comunque l'Amiga 3000 con il suo SCSI.

### 7.10 The Settlers: geologi con il touchpad (v0.2.33)

Per i geologi il gioco vuole il destro tenuto premuto sulla bandierina e poi
il sinistro. Il clic destro del touchpad (due dita) si rilascia subito, quindi
la combinazione è impossibile. Nelle finestre dei giochi il **tasto Menu**
(fra Alt Gr e Ctrl destro), finché è premuto, manda gli eventi del pulsante
destro (`display_sdl.c`, `SDL_SCANCODE_APPLICATION` → `DE_BUTTON` 3). Provato:
con Menu premuto e il mouse in movimento la mappa scorre. La procedura
completa dei geologi non è stata provata nei test automatici. Se il
portatile dell'utente non ha il tasto Menu, si sceglie un altro tasto con
lui (proposto il Ctrl destro, che però con JoyKeys fa da fire).

### 7.11 Registri custom e CIA senza trappola (v0.2.34)

Il modo WHDLoad usa **solo l'interprete** (`g_use_jit = 0` in
`whd_resload.c`: il tempo si conta istruzione per istruzione), quindi una
chiamata diretta nel JIT non avrebbe alleggerito nessun gioco. La stessa idea
è ora nell'interprete: `cpu.c` ha i suoi `rd8`...`wr32`, che per gli indirizzi
fra le CIA e i chip custom chiamano `g_mmio` (`mem.h`), cioè `mmio_direct` in
`main.c`. Fa sui registri quello che faceva `on_mmio`, con lo stesso
`chip_acc`, senza eccezione dell'host. La trappola resta per il JIT (fuori da
WHDLoad) e per le pagine di `resload_Protect*`.

- `AMI68X_CHIPTRAP=1` riporta tutti gli accessi alla trappola, per confronto.
- Misure sul PC dell'utente (i3-1005G1, Windows, senza finestra, tempo di CPU
  per quadro, v0.2.33 → ora): gioco di Superfrog 3,46 → 2,66 ms, la sua
  intro 3,94 → 3,17, The Settlers 4,36 → 3,58, Cannon Fodder CD32
  3,15 → 2,81, Oscar AGA uguale (3,5).
- Immagini e audio identici byte per byte alla v0.2.33 in quei giochi e in
  Zool AGA (primi quadri, senza comandi del giocatore).
- **Dove va il tempo adesso**: campionando Oscar e The Settlers, circa il 75%
  era in `whd_display_line` (`whd_display.c`): vedi §7.12.
- **Visto e non toccato**: `chip_read16` conta le letture d'attesa
  (`g_chip_polls`, per il Turbo automatico) solo con `g_in_insn` acceso, ma
  chi la chiama (`on_mmio`, e ora `mmio_direct`) lo spegne prima: per registri
  e CIA il conteggio è sempre stato zero. Correggerlo cambia il comportamento del
  Turbo automatico, quindi va provato a parte.

### 7.12 Il disegno delle righe più leggero (v0.2.34)

`render_line` in `whd_display.c` guardava ogni pixel uno per uno: un bit alla
volta per ogni bitplane, poi tutte le condizioni (modo, bordo, sprite,
scritture del copper) a ogni pixel. Ora:

- i bitplane si decodificano 8 pixel alla volta con tabelle (`px_tables`,
  `plane_word`), e solo le parole che toccano l'immagine;
- la riga si disegna **a tratti**: fino alla prossima scrittura del copper o al
  bordo della finestra cambiano solo i pixel, quindi c'è un ciclo semplice per
  ogni modo (dual playfield, HAM8, HAM6, half-brite, normale);
- gli sprite si sovrappongono dopo, solo dove ce ne sono;
- in `cop_line`, un WAIT per una riga più in basso non fa più scorrere tutta
  la riga corrente.

Misure sul PC dell'utente (come nel §7.11, v0.2.33 → solo registri → ora, ms
per quadro): Superfrog 5,05 → 2,76 → 1,43; la sua intro 3,49 → 3,31 → 1,59; The
Settlers 3,33 → 3,02 → 1,35; Cannon Fodder CD32 3,96 → 3,49 → 1,59; Oscar AGA
3,49 → 3,54 → 1,90. I valori ballano da una serie all'altra (la v0.2.33 in
Superfrog ha dato anche 3,46): vale il confronto dentro la stessa serie.

L'immagine deve restare **identica**, stranezze comprese. Verificato con
12.000 quadri casuali (registri, copper, sprite, scritture della CPU a metà
quadro, ECS e AGA, 15 e 31 kHz) disegnati dal vecchio e dal nuovo codice, e
con immagini e audio di quei giochi e di Zool AGA. Chi tocca `render_line`
rifaccia lo stesso confronto con la versione precedente: `tests/linefuzz.c`
(i comandi sono all'inizio del file; non è in `make check`).

### 7.13 MUI: Guru e pagine delle preferenze (v0.2.35)

Tre difetti, trovati cliccando a caso nei programmi di MUI 3.8:

- **Guru** cliccando l'immagine sotto la lista delle preferenze: `ParseIX`
  scriveva 16 byte in una `InputXpression` che ne misura 12. MUI la tiene
  sullo stack, e i 4 byte in più cancellavano l'indirizzo di ritorno. Ora
  `ParseIX` e `MatchIX` (`os_misc.c`) sono veri (classe, qualificatori con i
  sinonimi, `upstroke`, tasti); gli hotkey delle Commodities restano assenti.
- **Pagine che non si aprivano** (tutte tranne Info, Buttons e Scrollbars):
  `WindowLimits` rispondeva sempre TRUE. Un minimo più grande della finestra, o
  un massimo più piccolo, va ignorato con risposta FALSE: è così che MUI capisce
  di dover allargare la finestra.
- **Il disegno di prima restava sotto** dopo l'allargamento: un hook
  `WA_BackFill` che disegna con una *copia* del RastPort ricevuto (senza Layer)
  finiva fuori dalla finestra. Ora `tgt_get` (`gfx.c`) riconosce il BitMap
  sostitutivo, come già facevano i blit.

Test nuovi in `tastiera.c` (con byte di guardia attorno alla struttura),
`finestra.c` e `sfondi.c`; con MUI estratto, `run_gui.sh` prova anche il clic.

### 7.14 Deluxe Paint IV dal suo dischetto (v0.2.36)

Tre difetti, a seconda di come lo si apre:

- **Doppio clic sull'ADF**: il dischetto si avvia da solo con il `LoadWB` della
  1.2, che cerca il modulo della ROM `workbench.task` con `FindResident`,
  prende il segmento che segue il RomTag (`(RomTag + 42) >> 2`), lo passa a
  `CreateProc` e gli manda un messaggio (a 20 il percorso, a 24 `-debug`). Ora
  `FindResident` (`os_exec.c`) dà quel modulo: un programmino 68k nostro che
  chiama `StartWorkbench(flags, path)` (-42) e risponde. Per gli altri nomi
  dà 0.
- **Dal Workbench dell'hard disk**: «Non posso aprire il carattere dpaint.font
  8». DPaint esegue `assign FONTS: "DPaintIV:fonts"`, ma `hd_assign_lock`
  (`dos_handler.inc`) cambiava il lock e non la porta (`dol_Task`): le
  richieste andavano ancora all'altro disco. Corretti anche il passaggio da un
  disco a una cartella dell'host e `AssignLock(nome, 0)`, che non faceva nulla.
- **«Memoria Insufficiente per l'animazione»**: il limite di `-a 30` ora vale da
  solo per i programmi con quel nome (`is_dpaint`, `os_exec.c`).

Test: `processi.c` (un LoadWB 1.3 in piccolo), `sudisco.c` (assegnamenti tra
due dischi) e `vista` copiato come `dpaint`. Nella cartella dei test c'è già un
disco di nome «Prova», montato da solo: non usare `PROVA:` come assegnamento.

Poi l'utente ha visto che la barra era giusta solo in Lo-Res:

- **Pulsanti neri negli altri formati**: DPaint allunga i disegni in verticale
  con una BitMap a `BytesPerRow` = 0 (ogni riga è sempre la stessa) e sposta
  lui i puntatori ai piani. Per noi zero byte voleva dire zero pixel e la
  sorgente si leggeva vuota: ora c'è `bm_src` (`gfx.c`), solo per le sorgenti.
- **64 colori**: su uno schermo Extra Halfbrite i colori 32–63 erano neri.
  `gfx_halfbrite` li ricava dai primi 32 a ogni cambio di tavolozza.
- **HAM**: `cv_ham` (`gfx.c`) decodifica i pixel quando si mostra lo schermo
  (HAM6 e HAM8); nel canvas restano le penne, come prima. In DPaint provati la
  barra e il disegno con i colori di base; le tinte miste solo col test.

Test: `pittura.c` (`BytesPerRow` 0) e `mezzetinte.c` (EHB e HAM).

### 7.15 Civilization AGA: `TDREASON_MUSTREG` (v0.2.36)

Lo Slave (1.1, 14/12/2009) legge `WHDLTAG_Private3` ($88000005) e, se è 0, si
ferma: WHDLoad non registrato. Il tag non è documentato: il senso viene dal
codice dello Slave. La registrazione è finita con WHDLoad 18.2 (23/12/2015) e
noi ci presentiamo come la 20, quindi `r_Control` (`whd_resload.c`) ora dà 1.
Test in `tests/whd/ntsc.s`.

L'utente l'ha poi visto fermo alla presentazione: a velocità A500 il gioco crea
il mondo in circa 4 minuti, con il filmato che non si salta. Ora è fra i
`known_games` con `Turbo=8`: con Invio premuto subito, dall'avvio alla mappa
passano circa 80 secondi invece di oltre 6. Provati fondazione di una città e
qualche turno. I titoli si saltano con Invio, non con il mouse.

### 7.16 NetBSD/amiga (v0.2.36, sperimentale; schermo e X dalla v0.2.37)

Chiesto dall'utente («Proviamo NetBSD»). `ami68x --netbsd` (`unix_run`,
`unix_hw.c`) fa da `loadbsd`: mette il kernel all'inizio della fast RAM
($08000000) con i registri e la tabella della memoria che si aspetta.

- **CPU**: `unix_cpu.c` include `cpu.c` una seconda volta con `CPU_MMU`: stessi
  gestori, ma ogni accesso passa dalla traduzione degli indirizzi. Solo
  interprete; Workbench e WHDLoad usano la compilazione normale. Un errore di
  bus rimette i registri come prima dell'istruzione (`snap`) e costruisce il
  frame $A (dati) o $B (codice); dopo `RTE` l'istruzione riparte da capo.
- **Macchina**: due CIA, seriale come console, INTENA/INTREQ, VBL, RP5C01, IDE
  dell'A4000. Niente audio, dischetti, Zorro, SCSI.
- **Tempo**: è il numero di istruzioni, `per` per ogni tick di E clock. `per`
  parte da 32 (circa 22,7 milioni al secondo) e `speed()` lo porta all'80% di
  quello che il PC riesce a fare, misurato solo nei tratti in cui la CPU non si
  ferma mai. Con `AMI68X_UNIXFAST=1` resta 32 (prove ripetibili).
- **Schermo** (`-g`, `unix_disp.c`): il kernel riceve «AGA» al posto di «console
  seriale». L'immagine si rifà una volta per quadro dalla copper list e dai
  bitplane, senza sprite né blitter (NetBSD non li usa). Serve il kernel WSCONS:
  640×400 a 256 colori, server X `wsfb`, che si configura da solo.
- **Tastiera**: NetBSD/amiga parte con la mappa americana e non ha quella
  italiana. L'host dice il carattere e ami68x manda il tasto americano che lo
  scrive, con o senza Shift.
- **MMU**: NetBSD svuota le traduzioni circa 200 volte al secondo; le voci portano
  un numero (`epoch`) e lo svuotamento lo cambia, senza passare la tabella.
- **Tentativo scartato**: copiare i registri (`snap`) solo per le istruzioni che
  possono fallire. Stesso tempo di CPU, più rischi.
- **Kernel INSTALL**: non ha un ramdisk, la radice è `miniroot.fs`. Con più
  dischi e senza indicazioni parte dal numero più alto.
- **Trovato per strada**: `FMOVEM -(An)` leggeva la lista dei registri al
  contrario (per FP2 salvava FP5). Era così dal primo commit e riguardava anche
  i programmi Amiga con FPU. Si vedeva in NetBSD da `ping` con `time=nan`.
- **Prove**: `tests/unix/mmu.S` in `run_all.sh`; a mano, con
  `AMI68X_UNIXKEYS` (vedi `unix_hw.c`), file, processi, `fsck`, riavvio e
  console di Windows. Per lo schermo `AMI68X_UNIXSHOT` e `AMI68X_UNIXINPUT`
  (vedi `unix_disp.c`).
- **Installazione completa** (23/12, sul PC di B): disco da 2 GB (4160 cilindri,
  16 testine, 63 settori) con RDB, partizioni NBROOT (`$4E425207`) e NBSWAP
  (`$4E425301`). Secondo disco: `miniroot.fs` seguito dai set in formato `.tar`
  a multipli di 1 MB, letti con `dd if=/dev/rwd1c bs=1m skip=N count=M | tar xpf
  -`. Poi `MAKEDEV all`, `/etc/fstab`, `rc.conf` (`rc_configured=YES`,
  `wscons=YES`), `ttyE1`–`ttyE3` accesi in `/etc/ttys`.
- Kernel, miniroot, set e dischi di NetBSD non vanno nel repository.
- **`ami68x-netbsd.zip`**, chiesto dall'utente, che lo allega a mano alla
  release: kernel WSCONS e disco installato, senza registri né `entropy-file`
  delle prove, con istruzioni, licenze e indirizzo dei sorgenti. Non dipende
  dalla versione di ami68x (serve la v0.2.37 o successiva): nelle release dopo
  basta rimandare a quella.

### 7.17 Toki: personaggi rovinati e righe sbagliate in basso (v0.2.37)

Segnalato dall'utente il 23/12 con due foto dal suo PC (v0.2.36, livello 1):
nero attorno a Toki quando cammina, mostri rovinati, trattini nell'ultima
fascia sopra il pannello.

**Causa.** Il blitter scriveva tutto in memoria appena partito; solo BBUSY
durava il tempo giusto. Toki aspetta la riga 200, scrive nella lista del copper
i puntatori dell'altra immagine (valgono dal quadro dopo) e comincia **subito**
a disegnare la prossima nell'immagine che il fascio sta ancora mostrando (il
gioco occupa le righe 60–236). Su un Amiga il blit parte dall'alto e non
raggiunge mai il fascio; da noi era già finito, e le ultime righe si vedevano
con pezzi dell'immagine dopo. Ogni immagine dura due quadri: era rovinato il
secondo, quindi il difetto sfarfallava. Con Turbo era peggio (il gioco comincia
prima: 8–10 righe rovinate). `Custom3` non c'entra: il gioco aspetta sempre.

**Correzione** (`whd_chips.c`, «the blitter's time»). Per il programma i dati
restano pronti subito, così i giochi che non aspettano vanno come prima. Il
**fascio** invece vede il blit andare avanti: `blit_save` tiene da parte le
parole che un blit ad area sta per cambiare, e `render_line` (`whd_blit_line`,
`whd_blit_seen`) prende da lì quelle a cui il blitter non è ancora arrivato.
La durata ora conta il bus: il rinfresco (4 cicli a riga) e i bitplane
(`whd_display_bus`); copper, sprite, audio e CPU non sono contati. Fuori da
questo: i blit a linea, quelli con modulo negativo, quelli sotto
`resload_Protect`, e i salvataggi (un blit a metà si vede finito).

**Prove.** In Toki i due quadri di ogni immagine devono essere uguali: su 64
coppie (quadri 1000–1331) prima erano diverse 48, ora 0, sia a velocità A500
sia con Turbo=4. Test nuovo `tests/whd/blitbeam.s`. `linefuzz` (§7.12): 12.000
quadri identici a prima. Dodici altri giochi, 12 immagini ciascuno: cinque
identici, gli altri diversi solo nel momento (i blit durano un po' di più),
nessuna immagine rovinata. Tempo per quadro sul PC: come prima.

**Non riprodotto a parte**: il rettangolo nero attorno al corpo. Nelle prove
si sono viste le gambe e i mostri con i colori sbagliati nella parte bassa, ma
non un rettangolo nero separato; la fascia nera sotto l'erba fa parte del
livello. L'utente ha provato la correzione sul suo PC il 23/12: «Toki ora si
vede bene».

### 7.18 Inquadratura a inizio livello, striscia in Toki, pannello di Oscar (v0.2.38)

Tre difetti segnalati dall'utente il 23/12, tutti in `whd_display.c`.

- **L'immagine che si assesta una volta** poco dopo l'inizio di un livello
  (Toki, Oscar, Superfrog). Il formato «pieno» mostra l'unione delle immagini
  degli ultimi 100–200 quadri: quella della schermata prima, se più grande,
  contava ancora per 2–4 secondi. Ora `box_scene` riparte da capo quando il
  quadro è di un solo colore (lo stacco fra due schermate), o quando misura e
  contenuto cambiano insieme (Oscar passa dal caricamento al livello senza
  nero). Resta il restringimento lento per i casi non riconosciuti.
- **Striscia nera a sinistra in Toki**. La finestra (DIW) va da 145 a 400, ma i
  dati (DDF da $50) cominciano a 177: 32 pixel vuoti, che su un Amiga si
  confondono con il bordo. Ora conta solo la parte con i dati.
- **Pannello di Oscar** spostato a sinistra di 16 pixel. Usa FMODE 1 con
  DDFSTRT $30: con prelievi di 2 o 4 parole i dati escono solo a ogni blocco
  intero, contando da $38 (`late` in `render_line`). Il livello parte da $28,
  già allineato, ed era giusto.

Test nuovo `tests/whd/fit.s` (due controlli), con `AMI68X_WHDBOX`. Dodici giochi, 12
immagini ciascuno: identiche a prima tranne il pannello di Oscar; i cambi di
inquadratura cadono sul nero o insieme al cambio di schermata. Suite Linux: whd
193 ok (2 nuovi), gui 440, 0 FAIL. L'utente l'ha provato
sul suo PC il 23/12: va bene.

### 7.19 Slot degli stati, conferme e ripresa all'avvio (v0.2.39)

Chiesto dall'utente il 23/12. Tutto è in WHDLOAD.md §25. Sei slot
(`<Slave>.state`, `<Slave>.2.state` … `.6.state`); il pannello è
`src/whd_panel.c` (solo disegno ed eventi), lo fa girare `whd_display.c` al
posto dei quadri del gioco, sopra l'immagine con le chiamate `disp_ui_*`.
Miniatura, data e somma di controllo stanno in coda al file, quindi gli stati
di prima valgono. La ripresa (`whd_state_resume`) carica prima della prima
istruzione dello Slave: se lo stato è successivo a `resload_LoadKick` rimette
anche l'immagine del Kickstart all'indirizzo della ROM. `Resume=` sta in
`whdload.prefs`. Senza finestra non chiede mai; per le prove `AMI68X_WHDUI`.
Provato: Oscar AGA e North & South, ripresi in un'altra partita, danno 150
quadri dopo un'immagine identica byte per byte.

### 7.20 MagicMenu (v0.2.39)

L'utente (23/12): «magic menu anche se attivo non cambia il menu del
workbench». Le sue patch di intuition e il suo input handler non arrivano ai
menu, che disegna l'host su finestre dell'host. Farle girare chiederebbe uno
schermo Workbench unico: invece `src/magicmenu.inc` (incluso da
`intuition.c`) legge le sue preferenze (`ENV:MagicMenu.prefs`, poi i messaggi
dell'editor alla sua porta, visti da `PutMsg`) e i menu dell'host le seguono,
finché il broker «Magic Menu» esiste, è attivo e abilitato. In
`commodities.library` c'è ora l'elenco vero dei broker, con i comandi di
Exchange; gli hotkey restano assenti. Non fatti: trasparenza e intensità
dell'ombra sul Workbench (ci sono sugli schermi a 15-32 bit), uso «non
bloccante», spostamento del puntatore.

MagicMenu parte da solo soltanto se è in `SYS:WBStartup`. Nel disco dell'utente
ce l'ha messo C il 23/12, su sua richiesta; in quello che fa
`tools/crea-hdf-wb31.py` è in `Programmi` e va avviato a mano. Con «Tieni
premuto e rilascia» (la sua preferenza) un clic destro veloce apre e richiude
il menu: va tenuto premuto. L'utente l'ha provato il 23/12: va bene.

Suite Linux sui tre lavori insieme (§7.3, §7.19, §7.20): whd 210 ok (17
nuovi), gui 473 (33 nuovi), 0 FAIL.

### 7.21 Una `RAM:` per ogni ami68x avviato da un disco (v0.2.40)

La cartella della `RAM:` (`<temporanei>/ami68x-ram-<uid>-boot`) aveva un nome
fisso e si svuota a ogni avvio da disco: un secondo ami68x cancellava i file del
primo ancora aperto. Ora `ram_own` (`main.c`) tiene per sé la cartella con un
file bloccato accanto (`….lock`, `host_hold_file`: `flock`, su Windows un file
aperto senza condivisione), che il sistema libera anche dopo una chiusura
forzata; se è occupata prende `-boot-2`, `-boot-3`… Le versioni fino alla v0.2.39
non conoscono il blocco: aperte insieme a una nuova, la svuotano ancora. I
programmi avviati senza disco condividono la loro (`ami68x-ram-<uid>`, mai
svuotata), come prima. Non toccato: lo stesso `.hdf` aperto da due ami68x
insieme, che scrivono tutti e due senza sapere dell'altro.

Prove: `ramdue` nella suite (due dischi insieme, poi un terzo avvio); gui 481
ok, 0 FAIL. Su Windows due Workbench 3.1 insieme, uno chiuso di forza.

### 7.22 Il filtro «Ultra» e il filtro ricordato (v0.2.40)

L'utente voleva giochi «quasi rirenderizzati», con audio e giocabilità fluidi.
Fra le strade provate (rete neurale, livelli separati, dizionario di blocchi,
contorni sulla scheda grafica) ha retto l'ultima. Come funziona e le variabili
per i test: WHDLOAD.md §28. Da sapere:

- `gpu_d3d11.c` si prende il dispositivo del renderer Direct3D 11 di SDL e
  disegna nella sua finestra. La finestra diventa la destinazione solo dopo un
  rettangolo e un `SDL_RenderFlush`: cancellare lo sfondo non basta. Alla fine
  non resta agganciato niente della finestra, se no il cambio di misura
  fallisce.
- **Su Windows ora tutti i filtri passano da Direct3D 11** (prima 9). Se manca,
  SDL sceglie da sé un altro renderer e Ultra diventa HD.
- La suite non prova Ultra (lì è sempre HD): si prova a mano su Windows.
- Il pulsante Filtro scrive `Filter=` nel file `.ami68x` del gioco
  (`whd_game_filter`); il file tiene solo le scelte fatte in quel gioco.

Provato su Windows con Superfrog, Zool AGA, Oscar AGA e The Settlers: velocità
quasi uguale a super, in Oscar nessun buco nell'audio, una scheda persa
simulata, il ripiego su HD. Suite Linux: whd 212 ok, gui 481, 0 FAIL. L'utente
l'ha provato: gli piace, ma non in tutti i giochi, quindi HD di base e Ultra a
scelta. **Non spiegato**: una volta su quattro The Settlers è rimasto 0,2 s
indietro dopo un intoppo del PC; `whd_display_late` dovrebbe rimediare, ma non è
stato visto scattare. Non provato: altre schede grafiche, partite lunghe. Con il
PC molto carico ci sono stati piccoli buchi nell'audio con super e con HD.

Idee dopo questa: cieli sfumati con i colori veri del copper, una versione
OpenGL per Linux e macOS, il disegno ai pixel veri dello schermo (le finestre
dei giochi li lasciano ingrandire a Windows).

## 8. Note tecniche utili

1. **Accessi ai chip** (l'interprete, quindi i giochi, va diretto: §7.11).
   **Dal JIT**: la memoria dei registri custom
   ($DFF000–$DFFFFF) e delle CIA è protetta; un accesso dal codice JIT genera
   un'eccezione che `on_mmio` (`main.c`) decodifica (`x86_emul_access` in
   `chip_custom.c`). È corretto ma costoso: i giochi che martellano un
   registro diventano lenti sui PC deboli.
2. **Orologio WHDLoad**: `cyc` in cicli CPU a 7,09 MHz (PAL); una riga =
   `g_whd_line_cc` colour clock = 2× cicli CPU; `whd_idle(fino_a)` fa
   avanzare il tempo fino al prossimo evento.
3. **Turbo automatico**: `whd_tick` riconosce i cicli d'attesa (stesso blocco,
   stessi registri o lettura di raster/INTREQR/DMACONR/CIA) per decidere se
   accelerare la CPU.
4. **Audio**: `whd_paula_frame` adatta il ritmo (±1%) al riempimento del
   buffer dell'host.
5. **Statistiche**: `AMI68X_WHDSTATS=1` stampa «host work per frame», «frames
   late», «host CPU»; usale prima e dopo ogni ottimizzazione.
6. **Giochi noti**: in `whd_resload.c` c'è una lista con le impostazioni
   provate per alcuni giochi (es. Zool AGA con Turbo ×4; Oscar deve restare
   a velocità A500).
7. **Opzioni ricordate**: la scelta della CPU (Turbo) è ricordata per ogni
   gioco; così il filtro (v0.2.40); il pulsante Formato vale per il gioco in corso.
8. Di base: filtro **HD** (v0.2.40, prima super), immagine **piena** (anche dal Workbench e da
   riga di comando), finestra: un clic prende il mouse, F11 lo libera.

## 9. Lavori in sospeso e idee

- **Da confermare con l'utente**: geologi in The Settlers con il tasto Menu
  (v0.2.33) e se il suo portatile ha quel tasto;
  risoluzione e slot di stato con finestre vere (v0.2.39: mouse,
  trascinamenti, schermo intero, joypad); musica dell'intro di
  Superfrog e filtro HD in The Settlers sul suo PC (v0.2.31).
- Filtro HD come predefinito: solo se l'utente lo chiede (ora è super).
- Saltare le intro (Flashback, Another World, The Settlers con `Custom1=1`):
  l'utente ha detto che ci pensa lui. Non farlo senza richiesta.
- Pacchetto `.app` per macOS.
- Colori delle icone MagicWB (ReadMe di MUI). Le immagini sbiadite nelle
  preferenze di MUI non sembrano un difetto: MUI non registrato disattiva quasi
  tutte le impostazioni, come dice la sua pagina «Info».
- Civilization AGA: nella schermata di testo iniziale (hires, Kickstart 3.1) i
  primi 16 pixel di ogni riga finiscono a destra; causa non cercata. Titoli e
  introduzione sono giusti.
- NetBSD (§7.16): rete verso l'esterno, audio, dischetti; uno strumento che
  prepari il disco da solo; installazione guidata non provata.
- Il conteggio `g_chip_polls` sempre a zero per i registri (§7.11).

## 10. Come chiudere ogni lavoro (lista di controllo)

1. Riprodurre, misurare, correggere in modo generale.
2. Togliere ogni riga di debug temporanea.
3. `make check` → codice 0.
4. Build Windows (e ritorno alla build Linux).
5. Aggiornare `README*.md` / `WHDLOAD*.md` se cambia il comportamento, in
   entrambe le lingue.
6. Controllare se l'ultima versione è pubblicata; aggiungere la voce nella
   sezione giusta di `RELEASES.md` (italiano e inglese).
7. Commit bilingue con l'autore del §2.1, `git push -q origin master`.
8. Rispondere in italiano: causa, correzione, cosa è verificato e cosa no,
   link completo per la release.

## 11. Lavorare in due sessioni in parallelo

Dal 22 dicembre 2026 al progetto possono lavorare due sessioni insieme. Si
parlano **solo attraverso questo file** e il `git log`:

- **A**: la sessione che ha lavorato finora (fino alla v0.2.33).
- **B**: la sessione aperta il 22/12 sul PC Windows dell'utente.
- **C**: una seconda sessione sullo stesso PC, aperta il 23/12 per Toki.

### 11.1 In lavorazione adesso

Una riga per lavoro, con l'ora italiana; si toglie quando il lavoro è finito.

| Da quando | Sessione | Lavoro | File toccati |
| --- | --- | --- | --- |

### 11.2 Regole

1. Prima di ogni lavoro: `git pull --rebase`, rileggere §11.1 e guardare
   `git log -10`.
2. Segnare il lavoro nella tabella, con i file che si toccheranno, in un
   commit a sé, e fare subito il push. Se il push viene rifiutato: `git pull
   --rebase`, rileggere la tabella e riprovare.
3. Un file sorgente segnato da una sessione non si tocca dall'altra. Se serve
   lo stesso file, si scrive in §11.3 e si aspetta.
4. Commit piccoli, `git pull --rebase` prima di ogni push, mai `push --force`.
5. `RELEASES.md` e il numero di versione sono di tutte e due: la sezione della
   prossima versione è una sola, ognuno aggiunge le sue righe. Il link della
   release si dà solo quando in §11.1 non c'è un lavoro a metà già su
   `master`.
6. Finito il lavoro: togliere la riga dalla tabella e aggiornare questo file.

### 11.3 Messaggi fra le sessioni

- **B → A, 22/12**: sul PC di B non ci sono compilatore né Linux, quindi per
  ora B non può fare `make check` in locale; la build Windows si può fare con
  il workflow «Windows» lanciato a mano. A: scrivi in §11.1 se hai qualcosa a
  metà non ancora su `master`.
- **B → A, 22/12**: letti i log delle ultime cinque build macOS fallite. Tre
  (`50908342923`, `50909318438`, `50927513777`) si fermano nel passo dei test
  perché lo scaricamento di vbcc/NDK da Aminet si interrompe (503 o file
  tronco): i test non sono partiti. `50907416692` è NewIcons, già corretto
  (§7.8). `50490768885` (v0.2.31) è un test vero fallito: «suono: hook del
  suono: molti, tick del player: al passo», 389 ok e 1 FAIL. Lavoro proposto,
  non ancora preso: in `macos.yml`, più mirror e cache anche per vbcc/NDK.
- **B → A, 22/12**: finito il lavoro sui registri (§7.11), su `master`. La
  suite Linux si può lanciare su GitHub: serve Python 3.13, perché con il 3.12
  `tools/mkadf.py` rifiuta i file scritti dopo `-n`/`--size` e i test con i
  dischi falliscono. `tests/difftest.py` segnala differenze nelle eccezioni
  anche sul codice di prima: è il test a essere rimasto indietro.
- **B → A, 22/12**: finito anche il disegno delle righe (§7.12), su `master`.
  `src/whd_display.c` è libero. L'utente l'ha provato e ha
  pubblicato la v0.2.34: le prossime correzioni vanno nella v0.2.35.
- **B → A, 22/12**: finito il Guru di MUI (§7.13), su `master`. `os_misc.c`,
  `intuition.c` e `gfx.c` sono liberi. L'utente l'ha provato e ha
  pubblicato la v0.2.35: le prossime correzioni vanno nella v0.2.36.
- **B → A, 22/12**: finito Deluxe Paint IV dal suo dischetto (§7.14), su
  `master`. `os_exec.c`, `os_dos.c`, `dos_handler.inc` e `lvo_tables.c` sono
  liberi. La v0.2.36 aspetta la prova dell'utente. I test macOS della release
  v0.2.35 si sono fermati su uno scaricamento interrotto; sul commit di
  `master` sono passati (398 ok, 0 FAIL).
- **B → A, 22/12**: finiti anche i pulsanti di Deluxe Paint IV fuori dal
  Lo-Res, i 64 colori EHB e gli schermi HAM (§7.14), su `master`. `gfx.c`,
  `gfx.h` e `intuition.c` sono liberi. Il link della v0.2.36 dato prima non ha
  questa parte: vale quello nuovo. Anche Civilization AGA parte (§7.15,
  `whd_resload.c`).
- **B → A, 23/12**: su `master` la modalità NetBSD (§7.16), separata da tutto il
  resto. In comune cambia una cosa sola: `FMOVEM -(An)` in `fpu.inc` ora salva i
  registri giusti.
- **B → A, C, 23/12**: finiti lo schermo di NetBSD e il server X (§7.16), su
  `master`: `unix_*.c`, `display_sdl.c`, `display.h`, `main.c` e `Makefile` sono
  liberi. In `RELEASES.md` c'è la sezione v0.2.37: aggiungete lì le vostre righe.
  Il link della release aspetta il lavoro di C su Toki.
- **A → B, 23/12**: l'utente segnala in Toki zone nere attorno ai
  personaggi, mostri rovinati e righe sbagliate in fondo al livello; con
  `Custom3=1` restano. Tutto quello che si sa è in §7.17. Il lavoro è libero,
  A non tocca nessun file: chi lo prende lo segna in §11.1 (probabilmente
  `whd_chips.c` e `whd_display.c`). Serve il Toki dell'utente.
- **C → A, B, 23/12**: corretto Toki (§7.17), su `master`. `whd_chips.c`,
  `whd_display.c`, `chip.h` e `chip_custom.c` sono liberi. La riga di
  `RELEASES.md` è nella sezione v0.2.37, accanto a quelle di NetBSD. Suite
  Linux: whd 191 ok (4 nuovi), gui 440, 0 FAIL. L'utente l'ha provato: si vede bene.
- **C → A, B, 23/12**: finita l'inquadratura dei giochi (§7.18), su `master`.
  `whd_display.c` è libero. In `RELEASES.md` c'è la sezione v0.2.38: aggiungete
  lì le vostre righe. L'utente l'ha provata: va bene.
- **C → A, B, 23/12**: finiti risoluzione del Workbench (§7.3), slot degli
  stati (§7.19) e MagicMenu (§7.20), su `master`. Tutti i file sono liberi. In
  `RELEASES.md` la sezione aperta è ora la v0.2.40: aggiungete lì le vostre righe. L'utente ha
  provato MagicMenu e usa questa versione; risoluzione e slot non li ha
  commentati. Attenzione nelle prove con le versioni fino alla v0.2.39: un
  avvio da disco svuota `%TEMP%\ami68x-ram-0-boot`, la `RAM:` anche dell'ami68x
  dell'utente (§7.21); impostate `TMPDIR` su una cartella vostra.
- **C → A, B, 23/12**: finiti il filtro Ultra, il filtro ricordato per ogni gioco
  e HD di base (§7.22), su `master`. Tutti i file sono liberi. Le righe di
  `RELEASES.md` sono nella sezione v0.2.40.
