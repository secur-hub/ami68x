**Italiano** | [English](WHDLOAD.en.md)

# WHDLoad in ami68x: audit e progetto

Stato: **fatto**. Tutte le parti della roadmap (§7) ci sono, da M1 a M8 e
quelle dopo: i giochi e le demo installati con WHDLoad girano con
`ami68x --whdload` o con un doppio clic sull'icona, con i chip custom, i
CIA, l'audio, l'AGA, kickemu, lo scorrimento fluido e la barra della
finestra che salva e carica lo stato (§25). Come si usa, con gli
screenshot: [README](README.md#giochi-e-demo-whdload).

Questo documento è nato come audit e progetto: confronta l'architettura di
ami68x con quello che WHDLoad fa e chiede, e propone come arrivarci a
piccoli passi, ognuno con i suoi test. I paragrafi 1-7 descrivono ami68x
com'era prima di cominciare; dal paragrafo 8 in poi ogni parte fatta, con
le sue prove.

## 1. Che cos'è ami68x oggi (risposta breve)

ami68x è un **interprete/traduttore 68k con AmigaOS reimplementato in modo
nativo** (HLE). Non è un emulatore hardware completo e non è un semplice
launcher:

- la CPU 68000/68020 (+FPU) gira in un interprete a istruzioni predecodificate
  o nel JIT x86-64 (`src/cpu.c`, `src/translate.c`, `src/jit_x64.c`);
- exec, dos, graphics, intuition, gadtools, asl, datatypes, MUI... sono
  scritti in C sull'host: un programma che chiama le librerie le trova
  sempre, e una chiamata entra nell'host con un opcode line-A
  (`NATIVE(...)` in `src/os.c`);
- l'hardware Amiga (Agnus, Denise, Paula, CIA, copper, blitter) **non
  esiste**: la pagina di `$DFF000` contiene solo i due registri d'identità
  in sola lettura, il resto delle zone hardware non è mappato, e un programma
  che scrive sui chip si ferma con un Guru che lo dice (`src/mem.c`,
  `src/main.c`).

I giochi installati con WHDLoad sono quasi tutti programmi che **spengono
il sistema operativo e usano direttamente l'hardware**. Per loro il punto
forte di ami68x (il sistema operativo nativo) non serve, e quello che manca
(i chip custom) serve tutto. È la conclusione principale di questo audit.

## 2. Fonti verificate

- Pacchetto **WHDLoad_dev.lha** (WHDLoad 20.1, 13.10.2026), scaricato da
  `https://whdload.de/whdload/WHDLoad_dev.lha`, 3.187.158 byte, SHA-256
  `f43ca6e5abc228f37d561d3772aa0fa791e900a90a39a0e87b3f78711448d1f4`.
- Contenuto: `Include/whdload.i` (strutture e costanti), `whdmacros.i`,
  `Autodoc/whdload.doc` (3258 righe, tutte le funzioni `resload_*`),
  `Docs/en/*.html` (compreso `howto.html`), `Src/slave-examples/*.asm`
  (Slave d'esempio), `Src/sources/whdload/kick13.s`, `kick31.s` (i
  "kickemu"), `Src/qa/` (la suite di test di WHDLoad: `QA.Slave`, `qa.asm`,
  `qa.pl`, dati per i decompressori), programmi in `C/`.
- **Il sorgente del core di WHDLoad non c'è**: in `C/` c'è solo il binario
  `WHDLoad`. Licenza (`Docs/en/copy.html`): *"WHDLoad is copyright 1995-2026
  by Bert Jahn. All rights reserved. Commercial use is only allowed with an
  explicit, written permission by the author."* Solo WHDLoadArchiveFS /
  WHDLoad.VFS è BSD-2 (Teemu Suutari).
- Gli Slave d'esempio dichiarano `:Copyright. Public Domain`.

Quindi: ami68x **non esegue e non distribuisce il binario WHDLoad**. Si può
scrivere un'implementazione indipendente del comportamento documentato
(struttura dello Slave, funzioni `resload`), come fanno altri progetti.
Gli include e la suite QA si scaricano al momento dei test, con lo SHA-256
controllato, e non si mettono nel repository, come già si fa con vbcc e con
l'NDK da Aminet.

### La struttura dello Slave, controllata sui binari

Da `whdload.i` (righe 224-278): un solo hunk di codice, che inizia con
`ws_Security` (4: `moveq #-1,d0` + `rts`), `ws_ID` (8: `"WHDLOADS"`),
`ws_Version` (UWORD, +12), `ws_Flags` (UWORD, +14), `ws_BaseMemSize` (ULONG,
+16), `ws_ExecInstall` (ULONG, +20, deve essere 0), `ws_GameLoader` (RPTR =
offset a 16 bit dall'inizio, +24), `ws_CurrentDir` (+26), `ws_DontCache`
(+28); dalla versione 4 `ws_keydebug`/`ws_keyexit` (+30/+31); dalla 8
`ws_ExpMem` (LONG, +32, negativo = facoltativo); dalla 10 `ws_name`,
`ws_copy`, `ws_info` (+36/+38/+40); dalla 16 `ws_kickname`, `ws_kicksize`,
`ws_kickcrc` (+42/+44/+48); dalla 17 `ws_config` (+50); dalla 20
`ws_MemConfig` (+52). Ho letto con queste posizioni `QA.Slave` e
`readjoyport.slave` del pacchetto: nomi, BaseMem ($40000, $70000), ExpMem,
tasto d'uscita ($59 = F10) tornano giusti. Il parser leggerà solo i campi
che la `ws_Version` dello Slave prevede.

### Le convenzioni di chiamata (autodoc, "WHDLoad/--Overview--")

- la base `resload` arriva in **A0** quando WHDLoad chiama `ws_GameLoader`;
- è una "torre di JMP", come la base di una libreria, ma con passo di 4
  byte (`STRUCTURE ResidentLoader` in `whdload.i`: `resload_Abort` a +4,
  `resload_LoadFile` a +8, ... fino a `resload_ReadJoyPort`);
- parametri nei registri, risultato in D0 (a volte anche D1); **D0-D1/A0-A1
  distrutti**, gli altri conservati; **i condition code all'uscita
  corrispondono a D0.L**; alcune funzioni conservano tutti i registri (lo
  dice la NOTE di ognuna);
- `resload_Abort` prende i parametri **dallo stack** (`(a7)`, `4(a7)`,
  `8(a7)`) e non ritorna;
- i nomi dei file sono relativi: niente `/` all'inizio o alla fine, niente
  `//`, niente `:` (obbligatorio da WHDLoad 16.9);
- all'avvio `$4` (ExecBase) vale `$f0000001`, così un accesso al sistema
  operativo dà subito un errore (`howto.html`).

In ami68x una torre di 4 byte per funzione è naturale: ogni elemento diventa
un opcode line-A (la chiamata nativa che ami68x usa già per le librerie) più
`RTS`.

### Lo stato della macchina quando parte lo Slave

L'autodoc lo descrive per intero ("CONVENTIONS for ws_GameLoader"), ed è
quello che il modo WHDLoad di ami68x dovrà preparare:

- CPU: **SR = $2000** (supervisore, interrupt abilitati), **SSP =
  ws_BaseMemSize** (la fine della BaseMem), **USP = SSP - $400**, A0 = base
  resload, gli altri registri casuali; VBR, CACR e i registri MMU sono di
  WHDLoad e lo Slave non li deve toccare; la FPU non è inizializzata;
- BaseMem: `$0` = 0, `$4` = `$f0000001`, `$8-$3FF` = `$CCCCCCCC` (se la VBR è
  spostata), da `$400` alla fine `$CCCCCCCC`, e a `$1000` la lunga
  `$FFFFFFFE` (l'istruzione copper di fine lista);
- ExpMem riempita con `$DDDDDDDD`;
- chip: `dmacon` = 0, `intena` = 0, `cop1lc` = `cop2lc` = `$1000`, una macchina
  AGA messa in modo OCS;
- CIA: i valori di porte, direzioni, timer (`$21ff` su CIA-A, `$ffff` su
  CIA-B), ICR e maschere sono elencati uno per uno nell'autodoc.

## 3. Audit: supportato, parziale, mancante

| Componente | Stato | Dove / note |
|---|---|---|
| CPU 68000/68020, interi | **supportato** | `cpu.c`, JIT `jit_x64.c`, provata contro Musashi |
| FPU 68881/2 | parziale | `fpu.inc`, in double (non 80 bit) |
| Modo supervisore, SR, MOVEC VBR/CACR | **supportato** | nel modo WHDLoad SSP e USP veri (M4, §12) |
| Eccezioni ai vettori | **supportato** | nel modo WHDLoad dalla tabella del VBR (§12) |
| Interrupt hardware (livelli 1-6, autovettori) | **supportato** | nel modo WHDLoad (§12, §13) |
| STOP | **supportato** | il tempo va al prossimo evento (§12, §13) |
| Indirizzi a 24 bit (68000) | **supportato** | nel modo WHDLoad, per gli Slave da 68000 (§12) |
| Codice che si modifica da solo | **supportato** | `smc_write`, per pagine da 256 byte |
| Mappa di memoria | **supportato** | nel modo WHDLoad la chip RAM è tutta del gioco (BaseMem), la ExpMem nella fast RAM (§10, §20) |
| Registri custom `$DFF000` | **supportato** | `chip_custom.c` (§13-§15) |
| CIA A/B (timer, tastiera, joystick, TOD) | **supportato** | `whd_chips.c` (§13) |
| Copper, bitplane, sprite, Denise | **supportato** | `whd_display.c`, OCS/ECS e AGA, PAL, NTSC e 31 kHz (§14, §19, §21) |
| Blitter | **supportato** | `chip_custom.c`, con i tempi (§15) |
| Paula audio DMA | **supportato** | `whd_paula.c` (§15, §18) |
| Floppy DMA/MFM | non serve | con WHDLoad i dati arrivano da `resload_DiskLoad` |
| Caricatore hunk | **supportato** | `hunk.c`, con convalida dei limiti |
| Parser dello Slave | **supportato** (M1) | `whd_slave.c`, `ami68x --whdinfo` |
| Torre `resload` e dispatcher | **supportato** | `whd_resload.c` (§10) |
| File del gioco dall'host | **supportato** | solo dentro la cartella dei dati, anche in archivi e immagini disco (§10, §17) |
| Immagini disco | **supportato** | `DiskLoad` da `disk.N`; giochi installati su ADF/HDF (§10, §17) |
| Decompressori (RNC, Imploder, CrunchMania, TPWM) | **supportato** | `decrunch.c` (§11) |
| Patch list (`resload_Patch`) | **supportato** | `whd_patch.c` (§10) |
| Finestra host, tastiera, mouse | **supportato** | `display_sdl.c`: `disp_present`/`disp_present_rgb` vanno bene per un fotogramma per volta |
| Uscita (QuitKey) e ripristino | **supportato** | QuitKey e DebugKey; il gioco gira in un processo suo (§13) |
| Kickstart / kickemu | **supportato** | con la ROM dell'utente: ExpMem a $200000 e una copia all'indirizzo originale, senza `.RTB` (§20) |
| AGA | **supportato** | con `WHDLF_ReqAGA`, "AGA" nel nome dello Slave o l'opzione `AGA` (§19) |

## 4. Architettura proposta

Il gioco WHDLoad **non** gira dentro il Workbench nativo: con WHDLoad il
sistema operativo è spento comunque. Diventa un **secondo modo di ami68x**,
in un processo suo:

```
ami68x --whdload Giochi/IK+/IK+.slave       (o un'icona con Default Tool WHDLoad)
```

```
src/  (nuovi file, accanto agli altri)
  whd.h, whd_slave.c   parser e convalida dello Slave, --whdinfo      (M1, fatto)
  whd_resload.c        torre resload (line-A + RTS) e dispatcher, traccia delle chiamate
  whd_files.c          file e immagini disco, solo dentro la cartella del gioco
  whd_patch.c          motore delle patch list (PLCMD_*), con registro delle modifiche
  whd_decrunch.c       RNC1/2, Imploder, CrunchMania, TPWM
  chip_custom.c        registri $DFF000, DMACON, INTENA/INTREQ, blitter (già fatto, vedi 9); poi interrupt alla CPU
  chip_cia.c           CIA A/B: timer, ICR, tastiera seriale, porte joystick, TOD
  chip_copper.c, chip_denise.c   bitplane, sprite, colori -> fotogramma RGB per riga
  chip_paula.c         audio DMA -> mixer di audio.c (il blitter sta in chip_custom.c)
  chip_frame.c         orologio: righe PAL (313 x 227 color clock), budget di CPU per riga
```

Punti d'integrazione nel codice esistente:

1. **`main.c`**: un'opzione `--whdload` che non avvia l'OS nativo: chip RAM
   pulita da `$0` a BaseMem, ExpMem nella fast RAM, Slave e torre resload
   fuori dalla BaseMem, `$4 = $f0000001`, CPU in supervisore, salto a
   `ws_GameLoader` con A0 = base resload.
2. **`os.c`**: il meccanismo line-A per le chiamate native si usa per la
   torre resload, con una tabella sua.
3. **`mem.c`/`mem.h`**: nel modo WHDLoad, le zone `$DFF000` e `$BFD000-$BFEFFF`
   diventano I/O. Proposta: nel modo WHDLoad la CPU usa l'interprete (non il
   JIT) con letture/scritture che controllano l'indirizzo. Un A500 fa circa
   1 milione di istruzioni al secondo; l'interprete di ami68x ne fa
   centinaia di milioni, quindi il JIT qui non serve, almeno all'inizio.
4. **`cpu.c`**: SSP/USP veri, interrupt con maschera IPL e autovettori dalla
   VBR, STOP che aspetta un interrupt, eccezioni ai vettori della tabella
   (e i flag `WHDLF_Emul*` dello Slave), indirizzi a 24 bit come opzione.
5. **`display_sdl.c`**: un fotogramma RGB per ogni quadro (50 Hz) con
   `disp_present_rgb`; la tastiera SDL diventa codici raw sulla CIA-A.
6. **Workbench nativo**: un'icona con Default Tool `WHDLoad` e il tooltype
   `SLAVE=` lancia un nuovo processo `ami68x --whdload`, così il gioco non
   tocca la sessione del Workbench.

Uscita: il tasto `ws_keyexit` (o quello scelto dall'utente) e la chiusura
della finestra fanno quello che fa `resload_Abort`: il processo finisce e
chiude file, audio e finestra. Non resta niente da ripristinare, perché il
Workbench non è mai stato toccato.

## 5. Prima milestone: le API resload che servono

Primo caso di prova: **la suite QA ufficiale** (`Src/qa/QA.Slave`). Ogni
prova si sceglie con Custom1 (`resload_Control`, `WHDLTAG_CUSTOM1_GET`) e
finisce con `resload_Abort` e un codice `TDREASON_*`; il risultato atteso è
scritto in `qa.asm` accanto a ogni prova (tabella `TAB`). Molte prove
riguardano MMU, cache e lo "snoop" dei chip, e all'inizio le segneremo come
non applicabili; quelle su file, patch, CRC e decompressione si possono
usare subito, senza chip custom.

| Funzione | Uso in QA | Milestone |
|---|---|---|
| `resload_Abort` | fine di ogni prova | M2 |
| `resload_Control` (CUSTOM1-5, versioni) | scelta della prova | M2 |
| `resload_LoadFile`, `LoadFileOffset`, `GetFileSize` | 12 / 28 / 5 | M2 |
| `resload_SaveFile`, `SaveFileOffset`, `DeleteFile` | 5 / 6 / 8 | M2 |
| `resload_Examine`, `ExNext`, `ListFiles` | 3 | M2 |
| `resload_CRC16` | 16 | M2 |
| `resload_Patch`, `PatchSeg` | 27 / 2 | M2 |
| `resload_Relocate` | 2 | M2 |
| `resload_FlushCache`, `SetCACR`, `SetCPU`, `Delay` | 5 / - / - / 1 | M2 (senza effetto o quasi) |
| `resload_DiskLoad`, `DiskLoadDev` | 1 | M2 |
| `resload_Decrunch`, `LoadFileDecrunch`, `GetFileSizeDec` | 5 / 3 / 1 | M3 |
| `resload_Protect*`, `ProtectSMC` | 30+ | dopo M8 (§18, con le pagine dell'host) |
| `resload_VSNPrintF`, `Log` | - | M2 |
| `resload_ReadJoyPort` | 1 | M5 |
| `resload_LoadKick`, `Delta`, `GetCustom` | - | dopo M8 (§20, §21); `GetCustom` M2 |

Ogni funzione si scrive leggendo la sua voce dell'autodoc (registri in
ingresso e in uscita, registri distrutti, errori, NOTE). **Una funzione non
implementata non finge mai di riuscire**: ferma il gioco con un messaggio
che dice quale funzione manca, come fa ami68x con le librerie.

## 6. Rischi

- **Temporizzazione.** Molti giochi aspettano una riga del raster, il
  blitter libero o un timer CIA. ami68x non conta i cicli. Proposta: un
  budget di istruzioni per riga, regolabile; per i giochi che dipendono dai
  cicli esatti (effetti raster, contesa blitter/CPU) servirà di più. È il
  rischio più grande.
- **Dimensione del lavoro.** Le milestone M4-M7 sono, in pratica, un
  emulatore dei chipset OCS/ECS (copper, bitplane, sprite, blitter, Paula,
  CIA). È la parte che fa funzionare i giochi, ed è molto più grande della
  parte WHDLoad vera e propria.
- **Byte alto degli indirizzi** (68000 a 24 bit): servono alias della chip
  RAM ogni 16 MB o la maschera nell'interprete.
- **Telai delle eccezioni**: la scelta 68000 (senza formato) o 68020 (con
  formato) cambia lo stack; WHDLoad gira su entrambi. Si comincia da 68020,
  come ami68x oggi.
- **Licenze.** Il binario WHDLoad non si esegue e non si distribuisce. Gli
  Slave sono degli autori delle installazioni; i dati dei giochi e le ROM
  Kickstart li mette l'utente. Nel repository vanno solo codice nostro e
  test che scaricano il pacchetto DEV ufficiale controllandone lo SHA-256.
- **Sicurezza.** Il codice del gioco gira nello spazio guest; sull'host si
  leggono e scrivono solo file dentro la cartella del gioco, con i nomi
  convalidati (niente `..`, `/` iniziale, `:`); un `SaveFile` non può uscire
  di lì. Uno Slave malformato si rifiuta prima di eseguirne il codice.
- **Funzioni MMU** (`resload_Protect*`): senza MMU vanno controllate in
  ogni accesso; fatte dopo M8 con le pagine dell'host, che sono l'MMU
  (§18).
- **Kickemu**: i giochi che chiedono `kick13`/`kick31` vogliono una ROM
  originale; ami68x non può fornirla.

## 7. Roadmap a piccoli commit

| | Contenuto | Test |
|---|---|---|
| **M1** ✅ | `whd_slave.c`: parser e convalida; `ami68x --whdinfo Gioco.slave` stampa versione, flag, BaseMem, ExpMem, entry point, nomi, tasti | `QA.Slave` e `readjoyport.slave` dal pacchetto DEV; file troncati, ID sbagliato, offset fuori dal file, BaseMem assurda, più hunk, rilocazioni |
| **M2** ✅ | modo `--whdload` senza chip: memoria, torre resload, dispatcher con traccia (`AMI68X_WHDTRACE`), funzioni della tabella sopra | prove QA di file, patch, CRC16, Relocate, Examine; risultati confrontati con quelli attesi in `qa.asm` |
| **M3** ✅ | decompressori: RNC1/RNC2 (vecchi e nuovi), Imploder (`IMP!`, `ATN!`), TPWM, Crunch-Mania (`CrM!`/`CrM2`, anche "sampled") | file `good.*`, `bad.*`, `100.*`, `alien.*` della suite QA |
| **M4** ✅ | CPU: SSP/USP, interrupt e autovettori, STOP, trace, eccezioni alla tabella, flag `WHDLF_Emul*`, NoVBRMove, access fault, FullChip (§12) | `tests/whd/cpu.s`; prove QA 3020, 3032-3034, 3051-3053 |
| **M5** ✅ | orologio emulato, VBL a 50 Hz, pennello, CIA (timer, TOD, ICR, porta seriale), tastiera, QuitKey/DebugKey, `Delay` con gli interrupt, `ReadJoyPort` (§13) | `tests/whd/chips.s`; prova QA 7000 |
| **M6** ✅ | copper, bitplane (lowres/hires, 1-6 piani, EHB, HAM, dual playfield), sprite, fotogramma SDL, identità ECS (§14) | `tests/whd/display.s` fotografato e controllato pixel per pixel |
| **M7** ✅ | tempi del blitter (`BBUSY`, interrupt `BLIT`), Paula audio DMA, joystick, gamepad e mouse (§15) | `tests/whd/blitpaula.s`; il WAV misurato |
| **M8** ✅ | demo vere da Aminet; i cicli del 68000; matrice di compatibilità; icone `WHDLoad` dal Workbench e dalla Shell (§16) | `blitpaula.s` misura i cicli; un'icona con i tooltype lanciata dall'host, dal Workbench e dalla Shell |
| dopo M8 ✅ | `Data=` come archivio LhA/Zip; giochi installati su immagini disco (§17) | prove QA 6300-6448, 6600, 6610; un HDF di `tools/mkadf.py` |
| dopo M8 ✅ | `resload_Protect*` e `ProtectSMC` con le pagine dell'host; modulazione di `ADKCON` e filtro del LED (§18) | `tests/whd/protect.s`; `tests/whd/audio.s` con il WAV misurato |
| dopo M8 ✅ | AGA: 8 piani, `FMODE`, la palette a 24 bit, HAM8, dual playfield a 4+4 piani, sprite larghi e i loro banchi (§19) | `tests/whd/aga.s`; `display.s` di nuovo sull'AGA |
| dopo M8 ✅ | kickemu: il Kickstart dell'utente da `DEVS:Kickstarts`, all'indirizzo della ROM; `resload_LoadKick` (§20) | `tests/whd/kick.s` su immagini di `tests/whdkick.py` (non un Kickstart) |
| dopo M8 ✅ | `resload_Delta`; la macchina NTSC e il bit `PAL` di `BEAMCON0`; i modi a 31 kHz; lo scan doubling e gli sprite nel bordo; il joypad CD32 (§21) | `tests/whd/delta.s`, `ntsc.s`, `vga.s`, `scan.s`, `cd32pad.s` |
| dopo M8 ✅ | il bit `d` dei file dell'host (attributo esteso o flusso NTFS); la cache di scrittura con `FCFLUSH`; i confini della memoria ombra (§22) | prove QA 5611-5634, 5710-5726; `tests/vbcc/protezione.c` |
| dopo M8 ✅ | `AMI68X_WHDSTATS`: velocità, fotogrammi in ritardo, latenza e buchi dell'audio; l'audio senza buchi (pre-riempimento e frequenza che segue la scheda) (§23) | `display.s` con `AMI68X_WHDSTATS=1`; giochi e demo misurati a mano |
| dopo M8 ✅ | lo scorrimento fluido: vsync, l'emulazione agganciata a un monitor a 50/100 Hz, schermo intero a 50 Hz (`F12`, `Alt+Invio`, `FullScreen`), `Blend` sui monitor a 60 Hz, attese precise su Windows (§24) | `display.s` su monitor simulati a 50, 100 e 60 Hz, con e senza `Blend` |
| dopo M8 ✅ | la barra della finestra: salva e carica lo stato, schermo intero (§25) | `tests/whd/state.s`: uno stato salvato e caricato in un'altra partita |
| dopo M8 ✅ | `Turbo`: il 68000 da 2 a 8 volte più veloce, i chip al loro tempo; `Turbo=Auto` solo quando il gioco è in ritardo; un pulsante sulla barra, la scelta ricordata per ogni gioco (§26) | `tests/whd/turbo.s`: i giri di un ciclo in 10 fotogrammi |
| dopo M8 ✅ | `SteadyColors`: lo sfondo non lampeggia con il colore del puntatore (Monkey Island); un pulsante sulla barra, la scelta ricordata per ogni gioco (§27) | `tests/whd/steady.s`: lo sfondo e lo sprite al fotogramma 50 |
| dopo M8 ✅ | filtri (HD, ultra, super, nitido, CRT, liscio, morbido) e formato (originale, zoom sull'immagine del gioco, pieno); due pulsanti sulla barra per il gioco in corso, la scelta di base nelle impostazioni (§28) | `steady.s` con le opzioni e `whdload.prefs`; Cannon Fodder CD32 e Oscar a 1920 x 1080 a mano |
| poi | JIT nel modo WHDLoad: per ora no, vedi sotto | |

Il JIT nel modo WHDLoad non farebbe andare i giochi più veloci: il tempo
emulato si conta in cicli del 68000 (§16), quindi il gioco va alla stessa
velocità con l'interprete e con il JIT; il JIT userebbe solo meno CPU
dell'host. In cambio perderebbe quello che l'interprete dà per ogni
istruzione: le aree di `resload_Protect*` (§18), il codice automodificante
controllato, il PC esatto degli access fault, il trace. L'interprete va
circa 10 volte più veloce del tempo reale (Captured Dreams: 8000
fotogrammi, 160 secondi di Amiga, in 16 secondi con `AMI68X_WHDFAST=1`),
quindi resta l'interprete.

M1-M3 non hanno bisogno dei chip custom e danno già un sottosistema
provato. M4-M7 sono il grosso. Propongo di cominciare da M1.

## 8. M1: lo Slave letto e controllato

```
ami68x --whdinfo Giochi/Powder/Powder.Slave
```

stampa quello che lo Slave chiede, senza eseguirne niente: versione della
struttura, flag con i loro nomi, BaseMem, entry point, sottocartella dei
dati, tasto d'uscita (col nome del tasto), ExpMem obbligatoria o
facoltativa, nome, copyright, informazioni, i Kickstart (anche la tabella di
più Kickstart con `ws_kickcrc` = -1), la configurazione per la finestra
iniziale e le configurazioni di memoria alternative (`ws_MemConfig`).
Codice d'uscita: 0 Slave valido, 5 valido ma per un WHDLoad più nuovo (i
campi in più non si leggono, e non si potrà avviare), 10 Slave non valido
(il messaggio dice perché), 20 file illeggibile. I messaggi sono in
italiano o in inglese secondo la lingua del sistema (`AMI68X_LANG`).

Controlli (paragrafo 2 e autodoc): un solo hunk di codice; nessuna
rilocazione (blocchi vuoti ammessi); hunk di simboli e di debug ignorati;
`WHDLOADS`; struttura lunga quanto chiede `ws_Version`; BaseMem multiplo di
`$1000` fra `$2000` e `$200000`; ExpMem multiplo di `$1000`, al massimo
256 MB; `ws_ExecInstall` = 0; entry point pari, dentro il codice, dopo la
struttura; ogni RPTR dentro lo Slave e ogni stringa terminata da 0 entro
4096 byte; `ws_CurrentDir` relativo (niente `:`, `/` iniziale, `//`, `..`);
nomi dei Kickstart senza percorso e dimensione plausibile; `ws_MemConfig`
con le stesse regole di BaseMem/ExpMem. La sintassi di `ws_config` è
controllata secondo l'EBNF dell'autodoc, ma un errore lì è solo un avviso,
come in WHDLoad 20.1.

Test (`tests/run_whd.sh`, dentro `make check`):

- 76 casi: Slave costruiti dal test byte per byte (`tests/whdslaves.py`),
  validi per ogni versione della struttura (1-20, e 21 = più nuova) e
  malformati in ogni modo elencato sopra, ognuno col suo codice d'uscita e
  il suo messaggio; un caso controlla i messaggi in italiano;
- i tre Slave veri del pacchetto DEV ufficiale (`QA.Slave`, `QADC.Slave`,
  `readjoyport.slave`), scaricati da whdload.de con lo SHA-256 controllato
  ed estratti col lettore LhA di ami68x; se il pacchetto cambia versione la
  prova si salta, non fallisce.

Provato anche, a mano, su 17 Slave di giochi veri presi dalle installazioni
di whdload.de (versioni 17-21, con tabelle di Kickstart, `ws_config` e
`ws_MemConfig`), e con 300.000 Slave rovinati a caso sotto AddressSanitizer
e UBSan: nessuna lettura fuori dal file.

## 9. Prima dei chip: registri e blitter per Deluxe Paint IV

Deluxe Paint IV, un programma system-friendly, scrive in `DMACON` e usa il
blitter da sé. Per lui `src/chip_custom.c` dà già una parte di M5 e M7:

- la pagina `$DFF000` resta non mappata; il fault di un accesso viene
  gestito eseguendo l'istruzione x86 (load o store del JIT o
  dell'interprete) sui registri, poi si salta: niente passo-passo né
  modifiche al JIT. Su Linux e macOS nel gestore di `SIGSEGV`/`SIGBUS`, su
  Windows in quello vettoriale. L'interprete (quindi tutto il modo WHDLoad)
  dalla v0.2.34 non passa più dal fault: `cpu.c` riconosce gli indirizzi dei
  chip e delle CIA e va dritto ai registri (`g_mmio`, `mmio_direct` in
  `src/main.c`); `AMI68X_CHIPTRAP=1` riporta al fault, per confronto;
- registri leggibili (`DMACONR` con `BZERO`, `VPOSR`/`VHPOSR` dall'orologio
  dell'host, `INTENAR`, `INTREQR`, `ADKCONR`, ID dei chip, `POTGOR`,
  `SERDATR`), gli altri tengono quello che vi si scrive;
- blitter sincrono completo: area (quattro canali, scorrimenti, maschere,
  discendente, riempimento) e linee, sulla memoria o sui pixel di uno
  schermo.

Test: `tests/amiga/chiptest.c` (20 controlli, con il JIT e con
l'interprete, dentro `make check`). Per WHDLoad mancano ancora gli
interrupt alla CPU, i CIA, il copper, Denise e Paula, e un blitter che
duri il tempo giusto (`BBUSY`) quando i giochi lo aspettano.

## 10. M2: il modo `--whdload` e le funzioni resload

```
ami68x --whdload Giochi/Gioco/Gioco.Slave [Data=dir] [Custom1=n] [ButtonWait] ...
```

carica lo Slave come farebbe WHDLoad ed esegue il suo codice, con le
funzioni resload fatte in C. Non ci sono ancora i chip (niente schermo,
suono, interrupt): basta per gli Slave che caricano, controllano e
modificano file e codice, ed è la base per le milestone che seguono.

**Memoria.** La BaseMem è la chip RAM a 0 (le prime 2 MB della mappa di
ami68x), riempita come fa WHDLoad: `$CCCCCCCC`, con `$0` = 0,
`$4` = `$F0000001` e `$1000` = `$FFFFFFFE`; con `WHDLF_ClearMem` è tutta a
0. Lo Slave sta in fast RAM a `$40002000`, la torre resload a `$40000000`
(4 byte per funzione: un opcode line-A e un `RTS`), i dati privati (ora di
avvio, tabella dei tasti) a `$40000400`. La ExpMem segue lo Slave dopo
`$10000` byte vuoti, è riempita di `$DDDDDDDD` e il suo indirizzo è scritto
in `ws_ExpMem`. I CIA a `$BFD000` sono memoria semplice. La CPU parte in
supervisore (SR `$2000`), con SSP in cima alla BaseMem, USP `$400` più in
basso, A0 = torre resload e gli altri registri a valori riconoscibili
(`$D0D0D0D0`..., `$A0A0A0A0`...). Gira solo l'interprete: il JIT non serve
finché non ci sono i giochi veri.

**Funzioni fatte:** Abort, LoadFile, SaveFile, SetCACR, ListFiles,
FlushCache, GetFileSize, DiskLoad (`disk.N` nella cartella dei dati),
DiskLoadDev (nessun drive: errore 29), CRC16, Control (tutti i tag,
con `TAG_IGNORE`/`MORE`/`SKIP`), SaveFileOffset, LoadFileOffset, Relocate
(hunk CODE/DATA/BSS, RELOC32, RELOC32SHORT, DREL32, NAME, DEBUG, SYMBOL e i
tag CHIPPTR, FASTPTR, ALIGN, LOADSEG), Delay, DeleteFile, SetCPU, Patch e
PatchSeg (tutti i comandi PLCMD da 0 a 62, con IF/ELSE/ENDIF annidati),
Examine, ExNext, GetCustom, VSNPrintF, Log. Ogni argomento in memoria è
controllato come fa WHDLoad (aree fuori dalla memoria, aree scritte sopra
lo stack, nomi di file non validi), con gli stessi motivi d'uscita e gli
stessi messaggi. I file sono cercati senza distinguere maiuscole e
minuscole; la protezione Amiga è emulata coi permessi dell'host.
Examine ed ExNext scrivono il FileInfoBlock fino a `fib_Reserved` (228
byte) e lasciano stare i 32 byte riservati, come WHDLoad: il filesystem di
kickemu (`kickfs.s`) tiene lì subito dopo la posizione e la cache del file
aperto.
Con M3 (§11) anche Decrunch, LoadFileDecrunch e GetFileSizeDec.
Non ancora: ReadJoyPort
(M5), le funzioni Protect* (servono l'MMU: arrivate dopo M8, §18), LoadKick (§20) e Delta (§21). Uno Slave che
le chiama si ferma con un messaggio che dice in quale milestone arriveranno.

**Opzioni** (come quelle di WHDLoad, maiuscole e minuscole indifferenti):
`Slave=` (o il primo argomento), `Data=` (relativa alla cartella dello
Slave; senza, si usa `ws_CurrentDir` o la cartella dello Slave), `Custom=`,
`Custom1=`...`Custom5=` (decimale, `$hex` o `0x`), `ButtonWait`, `PreLoad`,
`NoFileCache`, `NoWriteCache`, `FileLog`, `SavePath=` (i file scritti vanno
lì e non nei dati; `T:` è la cartella temporanea dell'host) e `SaveDir=`.
`NoReq`, `NoNetwork` e `SplashDelay` sono accettate e ignorate. Con M4 e
M5 anche `NoVBRMove`, `FullChip` (§12) e `QuitKey=` (§13), con M7
`JoyKeys` e `NoJoyKeys` (§15), poi `AGA` ed `ECS` (§19), `FullScreen` e `Blend` (§24), `Turbo`, `Turbo=Auto` e `NoTurbo` (§26), `SteadyColors` e `NoSteadyColors` (§27), `Filter=` e `Fit=` (§28), `Resume=` (§25). Le immagini del Kickstart: `AMI68X_KICKSTARTS` (§20).

**Codice d'uscita**, lo stesso usato dalla suite QA di WHDLoad: 0 per
`TDREASON_OK`, 100 + il motivo per ogni altro `resload_Abort` (per esempio
143 = `TDREASON_FAILMSG`, 121 = `TDREASON_ILLEGALARGS`), 20 se si ferma
ami68x (funzione non ancora fatta, istruzione non valida, Slave rifiutato).
Con `AMI68X_WHDTRACE=1` ogni chiamata resload è stampata su stderr con i
suoi argomenti e il risultato, e il nome del file per le funzioni che ne
ricevono uno.

Test (`tests/run_whd.sh`, dentro `make check`):

- la suite QA ufficiale del pacchetto DEV (`QA.Slave` e `qa.asm`, scaricati
  da whdload.de con lo SHA-256 controllato e mai inclusi nel repository):
  `tests/whdqa.py` legge le prove di `qa.asm` come fa `qa.pl` e controlla
  il motivo d'uscita e il messaggio atteso di ognuna. Risultato con M2: 112 prove
  passate, 0 fallite; 212 saltate, ognuna con la milestone o il motivo
  (decompressori M3, FullChip ed eccezioni M4, interrupt M5, archivi come
  cartella dei dati, la memoria ombra di WHDLoad e il bit `d`, che sull'host
  non hanno equivalenti);
- `tests/whd/prova.s`, uno Slave nostro (assemblato con vasm se vbcc è
  stato scaricato per i test) che controlla registri e memoria all'avvio,
  Control, CRC16, VSNPrintF, i file (salva, leggi, offset, elenco,
  Examine/ExNext, cancella, IoErr), DiskLoad, Relocate con LOADSEG e
  ALIGN nella ExpMem, PatchSeg e Log; e che un controllo fallito diventi
  `TDREASON_FAILMSG`.

Per fare la prova, una mutazione voluta (il polinomio del CRC16 cambiato)
fa fallire la prova QA corrispondente.

## 11. M3: i decompressori

`resload_Decrunch`, `resload_LoadFileDecrunch` e `resload_GetFileSizeDec`
riconoscono e scompattano i formati che WHDLoad conosce:

| Formato | ID | Controlli |
|---|---|---|
| Rob Northen RNC1, vecchio e nuovo | `RNC` 1 | CRC dei dati compressi e scompattati (nuovo) |
| Rob Northen RNC2 | `RNC` 2 | CRC dei dati compressi e scompattati |
| Imploder e cloni | `IMP!`, `ATN!` | somma di controllo dell'intestazione |
| TPWM | `TPWM` | |
| Crunch-Mania, normale e "sampled" (delta) | `CrM!`, `CrM2`, `Crm!`, `Crm2` | |

Per tutti, il flusso deve finire esattamente alla dimensione scompattata
scritta nell'intestazione. Come fa WHDLoad: dati non compressi lasciano la
memoria com'è e danno 0; dati compressi ma rovinati fermano lo Slave con
`TDREASON_DECRUNCH` (codice d'uscita 130) e un messaggio che dice il
formato e il file. I dati sono scompattati in un buffer dell'host e poi
copiati, quindi sorgente e destinazione possono sovrapporsi in qualunque
modo (`Decrunch` sul posto, come fanno quasi tutti gli Slave).

Gli algoritmi (`src/decrunch.c`) sono portati in C dalla libreria
[ancient](https://github.com/temisu/ancient) di Teemu Suutari, licenza
BSD a 2 clausole: il testo della licenza è in testa al file.

Test:

- la suite QA: le prove dei file `good.*`, `bad.*`, `100.*` e `alien.*`
  ora passano (249 passate, 0 fallite; 75 rimandate a M4/M5 o senza
  equivalente, più gli archivi LhA/Zip come cartella dei dati, che restano
  per dopo);
- `tests/whd/prova.s`: un file TPWM generato dal test (`GetFileSizeDec`,
  `LoadFileDecrunch`, `Decrunch` sul posto, `Decrunch` di dati non
  compressi) e un file RNC1 con il CRC sbagliato, che deve fermare lo Slave;
- scompattati tutti i 25 file d'esempio della suite e confrontati con gli
  originali; 39.000 file rovinati a caso passati sotto AddressSanitizer e
  UBSan senza errori né perdite di memoria.

Per fare la prova, una mutazione voluta (la somma di controllo
dell'Imploder cambiata) fa fallire 16 prove QA.

## 12. M4: la CPU come la lascia WHDLoad

Codice: `src/whd_cpu.c`, con i ganci in `src/cpu.c` (`g_exc_hook`,
`cpu_frame`), `src/translate.c` (`g_run_hook`, prima di ogni blocco) e
`src/main.c` (`g_fault_hook`). Fuori dal modo `--whdload` i ganci sono
vuoti e ami68x si comporta come prima.

**Eccezioni.** Come WHDLoad, che sposta la tabella dei vettori con il VBR
(a meno di `NoVBRMove`): lo Slave vede VBR = 0 e la sua tabella a `$0`
della BaseMem, ma un'eccezione arriva al suo gestore solo se WHDLoad la fa
passare:

| Eccezione | Vettore | Al gestore dello Slave |
|---|---|---|
| interrupt (autovettori, livelli 1-7) | 25-31 | sempre |
| trace | 9 | sempre (Copylock e simili lo usano) |
| `TRAP #n` | 32-47 | con `WHDLF_EmulTrap` |
| istruzione illegale | 4 | con `WHDLF_EmulIllegal` |
| divisione per zero | 5 | con `WHDLF_EmulDivZero`; con `WHDLF_NoDivZero` è ignorata |
| `CHK`, `CHK2` | 6 | con `WHDLF_EmulChk` |
| `TRAPV`, `TRAPcc` | 7 | con `WHDLF_EmulTrapV` |
| violazione di privilegio | 8 | con `WHDLF_EmulPriv` |
| line-A, line-F | 10, 11 | con `WHDLF_EmulLineA`, `WHDLF_EmulLineF` |
| bus error, address error | 2, 3 | mai |

Con l'opzione `NoVBRMove` vanno tutte alla tabella, tranne bus e address
error. Le altre fermano il programma con `TDREASON_EXCEPTION` (codice
d'uscita 103) e un messaggio che dice quale eccezione, dove e, se il
vettore non è codice, cosa contiene. I frame sono quelli di un 68020:
formato 0, formato 2 (con l'indirizzo dell'istruzione) per `CHK`,
`TRAPV`/`TRAPcc`, divisione per zero e trace; `RTE` li riconosce entrambi.
In modo utente le istruzioni privilegiate (`MOVE` a SR, `ANDI`/`ORI`/`EORI`
a SR, `MOVE USP`, `MOVEC`, `RTE`, `STOP`, `RESET`) danno la violazione di
privilegio; `MOVE` da SR no, perché WHDLoad la emula come su un 68000 (prova
QA 4900). Un PC dispari è un address error.

**Interrupt e STOP.** Prima di ogni blocco il livello chiesto da
INTENA/INTREQ è confrontato con la maschera di SR; se è più alto (o è 7)
si prende l'autovettore, con la maschera alzata a quel livello. Una
scrittura in INTENA/INTREQ o in SR chiude il blocco, così l'interrupt
arriva subito dopo l'istruzione, come sulla macchina vera. `STOP` carica
SR e aspetta un interrupt (con M5 il tempo salta al prossimo evento); uno
`STOP` che nessun interrupt può svegliare (INTENA spento, nessuna sorgente
abilitata) ferma ami68x con un messaggio.

**Access fault.** Come sotto WHDLoad con la MMU, è accessibile solo la
memoria dello Slave: BaseMem, ExpMem, lo Slave, la torre resload, i chip
custom e i CIA. La chip RAM oltre la BaseMem, lo spazio Zorro II e i buchi
della fast RAM non sono mappati: una lettura o scrittura lì ferma il
programma con `TDREASON_ACCESSFAULT` (codice 124) e il messaggio di
WHDLoad, per esempio `Word Read from $FFFFFFFF`, con l'istruzione che l'ha
fatta. Il codice può girare solo in BaseMem, ExpMem, nello Slave e nella
torre; un salto altrove è un access fault su "Instruction stream". Il
callback `WHDLTAG_CBAF_SET` non è ancora chiamato.

**FullChip.** Con l'opzione `FullChip` la chip RAM oltre la BaseMem è
accessibile, riempita con un motivo noto e controllata alla fine, per
qualunque motivo finisca il programma: se è cambiata (il blitter che
scrive oltre la BaseMem, per esempio) il risultato è `TDREASON_FULLCHIP`
con il primo e l'ultimo indirizzo cambiati.

**24 bit.** Non emulati, e non serve: WHDLoad su un 68020 o superiore usa
già indirizzi a 32 bit, e i giochi che mettevano dati nel byte alto degli
indirizzi sono corretti dai loro Slave.

Test:

- la suite QA: passano ora anche le prove 3020 (address error), 3032-3034
  (access fault a `$FFFFFFFF` e `$FFFFFFFD`) e 3051-3053 (FullChip): 256
  passate, 0 fallite, 68 rimandate (interrupt dei chip M5, archivi come
  cartella dei dati, la memoria ombra di WHDLoad e il bit `d`);
- `tests/whd/cpu.s`, uno Slave nostro: `TRAP`, violazione di privilegio in
  modo utente, divisione per zero, `CHK`, `TRAPV`, line-A e `ILLEGAL` con
  i loro frame; trace su un'istruzione; l'interrupt di livello 1 (SOFT)
  trattenuto dalla maschera e preso quando scende; `STOP` svegliato
  dall'interrupt. Con `Custom1` da 1 a 6, i casi che devono fermarlo:
  line-F senza `WHDLF_EmulLineF`, lettura di `$F80000`, interrupt con il
  vettore non inizializzato, `STOP` senza interrupt, line-F con
  `NoVBRMove` (che invece arriva al gestore), scrittura oltre la BaseMem.

Per fare la prova, una mutazione voluta (la divisione per zero con il
frame di formato 0) fa fallire `cpu.s`. Le nuove protezioni hanno trovato
anche un errore in un nostro test: `prova.s` liberava 4 byte di stack in
più del dovuto, e `resload_Control`/`resload_Relocate` leggevano il
ti_Data di `TAG_DONE`, che può stare oltre la fine della memoria (ora non
lo leggono più, come AmigaOS).

## 13. M5: l'orologio, il VBL, i CIA e la tastiera

Codice: `src/whd_chips.c`; i registri dei CIA passano dallo stesso gestore
degli accessi dei chip custom (`chip_mmio_x86`), perché la loro pagina
non è mappata.

**L'orologio.** Il tempo emulato sono i cicli di un 68000 PAL a 7,09 MHz
spesi dalle istruzioni eseguite, presi dalle tabelle del manuale del 68000
(da M8, §16; prima era un numero fisso di 8 cicli per istruzione). Quando la CPU è
ferma (`STOP`) o WHDLoad aspetta (`resload_Delay`) il tempo salta subito
al prossimo evento. A ogni fotogramma il tempo emulato è tenuto al passo
con l'orologio dell'host: un fotogramma dura 20 ms veri (con
`AMI68X_WHDFAST=1`, per i test, nessuna attesa); se l'host resta indietro
di più di 200 ms non si cerca di recuperare.

**Dal tempo:** il pennello (`VPOSR`/`VHPOSR`, 313 righe di 227 colour
clock), l'interrupt del vertical blank (`VERTB`) all'inizio di ogni
fotogramma e i due CIA 8520:

- timer A e B, one-shot (che parte scrivendo il byte alto) o continui,
  `LOAD`, B che conta anche gli underflow di A;
- i contatori TOD (CIA-A i fotogrammi, CIA-B le righe), con il latch in
  lettura, lo stop in scrittura e l'allarme;
- l'ICR (letto si azzera; maschera con SET/CLR) e i loro interrupt: CIA-A
  al livello 2 (`PORTS`), CIA-B al livello 6 (`EXTER`);
- la porta A del CIA-A: i pulsanti di fuoco (non premuti) e i segnali del
  disco (nessun disco).

**La tastiera.** Un tasto arriva nel registro seriale del CIA-A come lo
manda la tastiera Amiga (ruotato e invertito), con l'interrupt SP; il
successivo aspetta l'handshake del programma (`SPMODE` in CRA) o 10 ms.
Il tasto d'uscita (`ws_keyexit` o l'opzione `QuitKey=`, F10 se nessuno dei
due) termina il programma come fa WHDLoad, il tasto di debug
(`ws_keydebug`) con `TDREASON_DEBUG`; con `NoVBRMove` WHDLoad non li vede
e deve pensarci lo Slave. I tasti arrivano dalla finestra (M6, §14) e,
per i test, da `AMI68X_WHDKEYS="fotogramma:codice,..."` (un codice con il
bit 7 è un tasto che si alza).

**resload.** `Delay` aspetta i decimi di secondo sul tempo emulato, o un
tasto o un pulsante premuto, e intanto gli interrupt del programma
continuano: dentro un interrupt si può chiamare `ReadJoyPort`, ogni altra
funzione resload dà `TDREASON_RESLOADTWICE`. `ReadJoyPort` dà un joystick
(o un mouse con `RJPF_WANTMOUSE`) sulle porte 0-3 e scrive `POTGO =
$FF00`; una porta che non esiste dà `TDREASON_ILLEGALARGS`. Joystick e
mouse sono collegati con M7 (§15).

Test:

- la suite QA: passa ora anche la prova 7000 (`ReadJoyPort` sbagliata da
  un interrupt di VBL durante `Delay`): 257 passate, 0 fallite, 67
  rimandate (archivi come cartella dei dati, la memoria ombra di WHDLoad e
  il bit `d`);
- `tests/whd/chips.s`, uno Slave nostro: il pennello che si muove; il
  timer A del CIA-A one-shot, letto dall'ICR, che si ferma da sé; cinque
  interrupt di VBL con `STOP` e il TOD del CIA-A che li conta; il timer B
  del CIA-B continuo con l'interrupt di livello 6; Esc giù e su dalla
  tastiera con l'handshake; `Delay(2)` che dura 10 fotogrammi mentre il VBL
  continua; `ReadJoyPort`. Con `Custom1`: F10 lo termina, e con
  `QuitKey=$45` lo termina Esc e non F10; una funzione resload da un
  interrupt durante `Delay` dà `RESLOADTWICE`; Help (`ws_keydebug`) dà
  `TDREASON_DEBUG`.

Per fare la prova, una mutazione voluta (il timer one-shot che non si
ferma) fa fallire `chips.s`.

## 14. M6: l'immagine (copper, bitplane, sprite)

Codice: `src/whd_display.c`. Riga per riga, man mano che l'orologio
emulato le fa passare (313 righe di 227 colour clock), poi il fotogramma
in una finestra SDL.

**La macchina.** ami68x si presenta come un Amiga ECS PAL: Agnus ECS
(`VPOSR` con l'identificativo $20 e il bit LOF), Denise ECS (`DENISEID` =
$FC), `WHDLTAG_CHIPREVBITS_GET` = 3. Uno Slave che chiede AGA
(`WHDLF_ReqAGA`) si fermava con `TDREASON_REQAGA`, come su un A500 con
WHDLoad; ora trova i chip AGA (§19).

**Il copper.** `MOVE` (4 colour clock ciascuno; i registri sotto $40 mai,
$40-$7E solo con `CDANG` in `COPCON`: altrimenti il copper si ferma, come
sul chip), `WAIT` e `SKIP` sulla posizione del pennello con le maschere (la
posizione verticale confrontata su 8 bit, con il bit 7 sempre confrontato),
`COPJMP1`/`COPJMP2` dalla lista o dalla CPU. A ogni fotogramma riparte da
`COP1LC`. Un colore cambiato a metà riga vale da quella posizione. I
puntatori dei bitplane, `BPLCONx`, i moduli e `DDFSTRT`/`DDFSTOP` scritti
dopo la fine del fetch della riga valgono dalla riga dopo, come sul chip
(The Settlers li cambia così alla fine di una riga: prima i piani
risultavano spostati e i colori sbagliati).

**I cicli del copper.** Il copper legge sui colour clock dispari; durante
il fetch dei bitplane (da `DDFSTRT` alla sua fine, sulle righe della
finestra) i piani gliene prendono alcuni: nell'unità di fetch (lowres 8
clock: piani 8 4 6 2 7 3 5 1; hires 4: 4 2 3 1; super hires 2: 2 1) quelli
pari dell'unità, cioè i piani 5, 6, 7, 8 in lowres, 3 e 4 in hires, 2 in
super hires; con `FMODE` l'unità sta all'inizio di un blocco 2 o 4 volte
più lungo (`cop_slot` in `src/whd_display.c`). Con 5 piani lowres un `MOVE`
costa in media 5,3 clock invece di 4. Superfrog conta su questo: alla
riga 255 aspetta la riga 307 con `WAIT $33DF`, e quel `WAIT` viene letto
solo quando la riga 256 è cominciata; con il copper sempre a 4 clock lo
leggeva ancora alla riga 255, l'attesa finiva subito e il terreno in
basso mostrava il cielo e la parte alta del livello.

**I bitplane.** Fra la prima e l'ultima riga della finestra (`DIWSTRT`,
`DIWSTOP`), da `DDFSTRT` a `DDFSTOP`, lowres o hires, da 1 a 6 piani, poi i
moduli (`BPL1MOD` per i piani dispari, `BPL2MOD` per i pari). Denise: lo
scorrimento di `BPLCON1` per ciascun playfield, la finestra orizzontale,
32 colori, extra half-brite (6 piani), HAM (6 piani), dual playfield con
`PF2PRI`, l'interlacciato (`LACE`) con fotogrammi lunghi e corti.

**Gli sprite.** Il DMA dalla riga $19: le parole di controllo, poi due
parole di dati a riga fra `VSTART` e `VSTOP`, poi le parole di controllo
successive; anche gli sprite scritti dalla CPU (`SPRxDATA` li accende,
`SPRxCTL` li spegne). Le coppie hanno i colori 16+4n, quelle "attached" 15
colori; le priorità rispetto ai playfield vengono da `BPLCON2`.

**La finestra.** Il fotogramma mostrato va dalla riga $1C alla $137 e
dalla posizione lowres $70 alla $1CF (352 x 284, un po' di overscan intorno
al classico 320 x 256), in pixel hires e con due righe dell'host per riga:
704 x 568. I tasti della finestra arrivano alla tastiera emulata (§13),
chiuderla termina il programma come il tasto d'uscita. Senza display, o
con `AMI68X_WHDNODISP=1`, si va avanti senza finestra; per i test
`AMI68X_WHDSHOT="fotogramma:file.bmp"` salva un fotogramma.

Mancano ancora: il blitter con i tempi veri e la Paula (M7), i conflitti di
DMA fra bitplane, sprite e CPU (la CPU non rallenta), le collisioni
(`CLXDAT`), lo scorrimento e la finestra ECS oltre i limiti OCS
(`DIWHIGH`, i modi productivity/superhires).

Test:

- la suite QA: 257 passate, 0 fallite, 67 rimandate, come con M5;
- `tests/whd/display.s`, uno Slave nostro che il test fotografa al
  fotogramma 50 controllando i pixel (`tests/bmppix.py`): lowres a 2 piani
  con la finestra e il fetch dei dati, uno sprite davanti al playfield, il
  copper che cambia il colore di fondo a una riga e a metà di un'altra;
  con `Custom1` extra half-brite, dual playfield con il playfield 2 davanti
  e HAM.

Per fare la prova, una mutazione voluta (il `WAIT` del copper che non
aspetta) fa fallire `display.s`.

## 15. M7: blitter, audio e porte

Codice: i tempi del blitter in `src/whd_chips.c` (il blitter stesso è
quello di `src/chip_custom.c`, §9), la Paula in `src/whd_paula.c`, joystick
e mouse in `src/whd_input.c`.

**Il blitter.** I dati sono pronti appena si scrive `BLTSIZE` (o
`BLTSIZH`), ma il blit dura quanto sul chip: i cicli di memoria a parola
secondo i canali usati (la tabella del Hardware Reference Manual, da 2 a 4)
o 4 a punto per una linea, 2 cicli della CPU ciascuno. Fino ad allora
`DMACONR` ha `BBUSY`; alla fine arriva l'interrupt `BLIT` (livello 3), che
sveglia anche uno `STOP`. Un programma che aspetta leggendo `DMACONR` fa
andare avanti il tempo (metà di quello che manca a ogni lettura, come il
suo ciclo d'attesa): non serve un accesso al registro per ogni ciclo. La
CPU non rallenta mentre il blitter lavora (`BLTPRI`, "blitter nasty").
Il blitter usa i cicli che il rinfresco e i bitplane lasciano liberi, quindi
un blit dura di più mentre si vede l'immagine. Il programma trova i dati
subito, ma il fascio no: le parole che un blit ad area non ha ancora
raggiunto si vedono com'erano (Toki disegna l'immagine successiva in quella
ancora sullo schermo).

**La Paula.** I quattro canali audio in DMA: da `AUDxLC`, `AUDxLEN` parole,
un byte ogni `AUDxPER` colour clock (almeno 124), al volume `AUDxVOL`;
posizione e lunghezza riprese alla fine di ogni blocco, con l'interrupt del
canale (livello 4) quando vengono prese, così il programma può già
preparare il blocco dopo. Quando un canale parte (il suo bit in `DMACON`),
posizione e lunghezza sono prese subito, alla scrittura: molti giochi (gli
effetti di Flashback) scrivono subito dopo quelle del blocco da ripetere,
spesso una parola muta, e il campione deve suonare lo stesso. Con il DMA spento, le parole scritte in `AUDxDAT`
suonano una volta ciascuna, con l'interrupt quando la Paula vuole la
successiva. I canali 0 e 3 a sinistra, 1 e 2 a destra (un quarto di
ciascun lato va all'altro, per le cuffie). I campioni si fanno sul tempo
emulato, alla frequenza dell'host, e un thread SDL li suona; il tempo è
tenuto al passo con l'host a ogni fotogramma, quindi arrivano alla velocità
giusta. La modulazione di `ADKCON` e il filtro passa-basso (il LED) sono
arrivati dopo M8 (§18). `AMI68X_AUDIO=none` non suona;
`AMI68X_WHDWAV=file.wav` scrive tutto il suono in un WAV, sul tempo
emulato (test). La scheda audio dell'host: il driver che SDL sceglie
(WASAPI su Windows), altrimenti gli altri a turno (DirectSound, winmm);
senza console, `whdload.log` dice quale suona, o perché nessuno.

**Le porte.** Porta 0: il mouse dell'host sulla finestra (`JOY0DAT` conta
un pixel lowres o una riga per volta; tasto sinistro sul bit 6 della porta
A del CIA-A, destro e centrale su `POTGOR`). Porta 1: il primo gamepad o
joystick dell'host (levetta o croce, A fuoco, B secondo pulsante, Start),
e con l'opzione `JoyKeys` i tasti cursore, Ctrl come fuoco e Alt destro
come secondo pulsante (quei tasti allora non arrivano alla tastiera).
Il gioco muove il suo puntatore con i conteggi del mouse, veloce e lontano
quanto vuole, e il puntatore dell'host non può restargli sopra: un clic
nella finestra prende il mouse, come negli emulatori (il puntatore
dell'host sparisce e resta solo quello del gioco; quel clic non arriva al
gioco) e `F11` lo libera o lo riprende; il titolo della finestra lo dice.
Il tasto Menu della tastiera (quello fra Alt Gr e Ctrl di destra), tenuto
premuto, è il pulsante destro del mouse tenuto premuto: con il touchpad di
un portatile si può così tenere il destro e cliccare il sinistro (in The
Settlers il destro sulla bandierina e poi il sinistro, per i geologi).
Su Windows la tastiera fa da joystick già senza l'opzione; per i giochi
che vogliono i tasti cursore, Ctrl o Alt come tasti c'è `NoJoyKeys`
(anche come tooltype dell'icona);
`JOY1DAT` codificato come l'hardware, fuoco sul bit 7 della porta A del
CIA-A, secondo pulsante su `POTGOR`. `resload_ReadJoyPort` legge gli
stessi, con i contatori del mouse per `RJPF_WANTMOUSE`, e `resload_Delay`
finisce anche con un pulsante premuto. Per i test
`AMI68X_WHDJOY="fotogramma:bit,..."` e
`AMI68X_WHDMOUSE="fotogramma:dx/dy/pulsanti,..."`.

Test:

- la suite QA: 257 passate, 0 fallite, 67 rimandate, come prima;
- `tests/whd/blitpaula.s`, uno Slave nostro: `BBUSY` subito dopo
  `BLTSIZE`, l'attesa che finisce dopo qualche lettura, `BLIT` in
  `INTREQR`, un clear e una copia con scorrimento, l'interrupt `BLIT` che
  sveglia `STOP`; il canale 0 con un'onda quadra, dieci interrupt `AUD0`
  con `STOP` alla distanza giusta (63 righe); il joystick (`JOY1DAT`, il
  fuoco sul CIA-A, `ReadJoyPort`) e il mouse (`JOY0DAT`, il tasto,
  `ReadJoyPort` con `RJPF_WANTMOUSE`). Il WAV prodotto è misurato
  (`tests/wavsquare.py`): 2216,8 Hz, con le ampiezze attese sui due lati;
- `tests/whd/blitbeam.s`: un blit sopra il bitplane che si sta mostrando,
  dall'alto e dal basso; fin dove il fascio arriva prima si vede quello che
  c'era.

Per fare la prova, due mutazioni volute (il blit che finisce subito,
l'interrupt audio che non arriva) fanno fallire `blitpaula.s`.

## 16. M8: demo vere, i cicli del 68000, le icone

Codice: `src/cputime.c` (i cicli), `info_tooltypes` e `whd_run` in
`src/whd_resload.c` (le icone), il comando `WHDLoad` in fondo a
`src/os_dos.c`, `host_spawn_self` in `src/util.c` e `src/win32.c`.

**I cicli.** Con un numero fisso di cicli per istruzione la CPU era troppo
veloce nei cicli stretti: in "Electrons at Work" di TEK l'interrupt `BLIT`
arrivava mentre il player (P61) si inizializzava, con A6 non ancora a
`$DFF000`, e la demo restava sul caricamento. Ora ogni istruzione, quando
viene decodificata, riceve i suoi cicli dalle tabelle del manuale del
68000 (modo d'indirizzamento, dimensione, registro o memoria); per quelle
che dipendono dai dati si prende un valore tipico (`Bcc` preso 10,
scorrimento di 4 bit, `MULU` 70, `DIVU` 140). Il blocco interpretato somma
i cicli e l'orologio dei chip li usa (solo nel modo WHDLoad, che non usa il
JIT). `tests/whd/blitpaula.s` misura un ciclo `NOP`/`DBF` di 8000 giri
(112000 cicli, 246,7 righe di 454 cicli) col pennello: una CPU più lenta o
più veloce del 12% fa fallire la prova.

**Lo stack.** WHDLoad tiene per sé 64 byte sotto lo stack attivo (e
l'indirizzo di ritorno) e 64 sotto l'altro: un'area di file che li tocca è
un errore. Solo però per le funzioni a cui si passa una lunghezza;
`LoadFile`, `LoadFileDecrunch` e `Decrunch` non ne hanno e WHDLoad non le
controlla (lo Slave di "Elysium" di Sanity carica il file decompresso in
una memoria che arriva allo stack). ami68x ora fa lo stesso.

**Le icone.** Un gioco installato è una cartella con lo Slave, i dati e
un'icona progetto il cui programma (Default Tool) è `WHDLoad`; i tooltype
sono le opzioni (`Slave=`, `Data=`, `PreLoad`, `Custom1=`...). ami68x non
esegue WHDLoad: chi carica un programma di nome `WHDLoad` (il Workbench
con `LoadSeg`, la Shell, `ami68x -w WHDLoad`) riceve un piccolo programma
di ami68x che avvia un altro ami68x sull'host, con `--whdload` sull'icona
(dal Workbench) o sugli argomenti (dalla Shell, dove i nomi Amiga con un
dispositivo diventano percorsi dell'host). Quell'ami68x ha una macchina per
sé, come WHDLoad prende l'Amiga; il Workbench resta aperto. Su Windows
`ami68x.exe` non ha una console sua, e il secondo non apre nessuna finestra
di console: senza una console da cui è partito, i suoi messaggi vanno in
`%USERPROFILE%\.ami68x\whdload.log` e, se il gioco si ferma con un errore,
una finestra ne mostra le ultime righe. Prima si
apriva una console vuota dietro il gioco, e chiuderla chiudeva il gioco.
Dopo un errore del programma (Access Fault, eccezione, STOP senza
interrupt), sotto i registri il log ha anche le righe `  # ` (che la
finestra non mostra): lo Slave e dove stanno BaseMem ed ExpMem, il file del
Kickstart usato, gli ultimi 64 blocchi eseguiti, il codice attorno
all'istruzione e la cima dello stack: quanto serve per capire, dal log di
chi gioca, dove il programma è andato storto.
`ami68x --whdload Gioco.info` fa la stessa cosa dall'host: la cartella
corrente diventa quella dell'icona, i tooltype vengono prima delle opzioni
date a mano, quelli fra parentesi ("`(PreLoad)`") sono spenti. Come WHDLoad, ami68x legge solo i suoi tooltype: gli altri (le
immagini di NewIcons, `IM1=` e `IM2=`) non sono opzioni e non vengono
segnalati. Il nome dello Slave vale con le maiuscole che vuole, come in
AmigaDOS: `Slave=North&South.slave` trova `North&South.Slave` anche su un
disco dell'host che le distingue (Linux). Per ora il
gioco deve stare in una cartella del computer (per esempio Work:): da
un'immagine disco ami68x dice di copiarlo.

Lungo la strada: avviando l'HDF con il Workbench 3.1, il Workbench del
disco scriveva oltre gli 80 byte pubblici di IntuitionBase e, dal commit di
ABasiC, finiva sopra uno stub di ami68x (Guru "unknown line-A opcode"):
IntuitionBase ha ora 1024 byte.

**Matrice di compatibilità.** Provate con le installazioni di whdload.de e i
dati di Aminet (né gli uni né gli altri sono in questo repository):

| Programma | Risultato |
|---|---|
| Lemon, "Announce" | va: immagini, testo, crediti, parte 3D, musica; il clic del mouse fa andare avanti |
| TEK, "Electrons at Work" | va: viso, logo, musica (dopo i cicli veri) |
| Rebels, "Coma" | va: vettori, figura 3D |
| Sanity, "Elysium" | va: la prima volta decomprime e salva il file, poi immagini con zoom e musica |
| TSL, "Announcetro" | no: `TDREASON_WRONGVER`, il file di Aminet non è la versione dell'installazione |
| TBL, "Captured Dreams" | no: chiede l'AGA (`TDREASON_REQAGA`); va dopo §19 |
| Ocean, "The Addams Family" (Slave 1.3, immagine disco) | va: titoli, logo Ocean, menu, il gioco con lo scorrimento, la musica |
| Flair, "Oscar" AGA (Slave 1.8) | va dopo §19: logo, comandi, caricamento, il gioco che scorre, la musica; l'AGA dal nome dello Slave |
| Infogrames, "North & South" (Slave 1.5, Kickstart 1.3) | va: logo, crediti con la musica, la lingua scelta con il mouse, il titolo e il menu |
| Delphine, "Another World" italiano (Slave 2.4, Kickstart 1.3) | va fino alla ruota dei codici (lo Slave la toglie solo alle versioni francese e inglese); prima si fermava con `TDREASON_DOSREAD` 103, perché `resload_Examine` scriveva i 32 byte riservati del FIB sopra il lock di `kickfs.s` |
| Sensible, "Cannon Fodder" CD32 (Slave 1.2, per WHDLoad 13) | va: introduzione, missione 1 e il gioco; prima si fermava con `TDREASON_PATCHALIGN` (un `PL_L` a un indirizzo dispari: WHDLoad controlla l'allineamento solo per gli Slave fatti per la 17 o successive) e poi con un'istruzione illegale (un `PL_S` di 2 byte: WHDLoad ci scrive un `NOP`, non un `BRA.W`) |
| MicroProse, "Civilization" AGA (Slave 1.1 del 2009, Kickstart 3.1) | va: scelta dei comandi, titoli, introduzione e partita (fondata una città, passati i turni), con `Turbo=8` da solo (§26); prima si fermava con `TDREASON_MUSTREG` (`WHDLTAG_Private3` a 0, cioè WHDLoad non registrato: la registrazione non esiste più dalla 18.2, e ora ami68x risponde 1) |

Test:

- la suite QA: 257 passate, 0 fallite, 67 rimandate;
- `blitpaula.s` con la misura dei cicli;
- un'icona fatta da `tests/whdicon.py` (un'immagine, il Default Tool,
  i tooltype `Slave=display.slave`, `(Custom1=3)`, `Custom1=2`, `PreLoad`)
  lanciata con `ami68x --whdload Game.info`, con `ami68x -w WHDLoad Game`
  (il messaggio WBStartup del Workbench) e dalla Shell con
  `tests/whd/shellcmd.s` (`SystemTagList("WHDLoad Slave=... Custom1=2")`):
  ogni volta il fotogramma 50 di `display.s` in EHB, controllato pixel per
  pixel.

Per fare la prova: un 68000 più lento del 12% fa fallire `blitpaula.s`, un
`WHDLoad` non riconosciuto fa fallire le prove dal Workbench e dalla Shell.
In locale, il doppio clic sull'icona nel vero Workbench 3.1 di un HDF ha
avviato il gioco con i suoi tooltype.

## 17. Dopo M8: archivi come dati, giochi su immagini disco

Codice: `src/whd_vfs.c` (gli archivi), il comando `WHDLoad` in fondo a
`src/os_dos.c` (le immagini disco), `host_spawn_self_h`,
`host_spawn_ended` e `host_rm_tree` in `src/util.c` e `src/win32.c`.

**`Data=` come archivio.** Come il VFS di WHDLoad, `Data=gioco.lha` o
`Data=gioco.zip` (anche la `CurrentDir` dello Slave) è un archivio invece di
una cartella. ami68x lo spacchetta una volta, all'avvio, in una cartella
temporanea dell'host, che diventa la cartella dei dati e viene cancellata
all'uscita; tutte le funzioni resload restano quelle di sempre. I dati sono
in sola lettura: senza `SavePath` una scrittura o una cancellazione fallisce
con `ERROR_DISK_WRITE_PROTECTED` (214), come in WHDLoad. Gli LhA passano da
`src/lha.c` (`-lh0-`, `-lh5-`, `-lh6-`, `-lh7-`); gli Zip possono essere
memorizzati o compressi con deflate, decodificato da un decompressore
scritto qui seguendo l'RFC 1951, con il CRC-32 di ogni file controllato.
Nomi assoluti o con `..` non vengono scritti.

**Giochi su immagini disco.** Un gioco installato in un HDF o in un ADF non
è raggiungibile dall'altro ami68x, e due programmi che scrivono sulla stessa
immagine la rovinerebbero. Il comando `WHDLoad` di ami68x allora copia la
cartella del gioco (quella dell'icona, o la cartella corrente nella Shell)
in una cartella temporanea dell'host (al massimo 512 MB), avvia lì l'altro
ami68x e aspetta che finisca con `Delay()` di mezzo secondo, così il
Workbench resta vivo; poi rimette sull'immagine i file nuovi o cambiati
(salvataggi, punteggi) e cancella quelli che il gioco ha cancellato. I file
non toccati non vengono riscritti.

Test:

- la suite QA: 307 passate, 0 fallite, 17 rimandate (la memoria ombra e il
  bit `d`, che sull'host non hanno senso); le 50 nuove sono quelle con
  `Data=data.lha` e `Data=data.zip` del pacchetto DEV, comprese le due
  scritture che devono fallire con 214;
- il decompressore deflate su archivi fatti da Python ai livelli 0-9 (file
  vuoti, casuali, ripetitivi, sottocartelle) e su uno danneggiato;
- un HDF fatto da `tools/mkadf.py` con la cartella del gioco: avviato con
  `ami68x -w WHDLoad DH0:Gioco/Game` (il messaggio del Workbench) e dalla
  Shell (`CD DH0:Gioco` + `WHDLoad Slave=...`); il fotogramma salvato dal
  gioco torna sull'HDF, letto con `xdftool`, e il filesystem resta integro.

## 18. Dopo M8: `resload_Protect*` e `ADKCON`

Codice: `src/whd_cpu.c` (le aree protette), `x86_emul_access` in
`src/chip_custom.c`, `g_page_hook` in `src/main.c`, `host_mem_protect` in
`src/util.c` e `src/win32.c`; `src/whd_paula.c` (modulazione e filtro).

**Le aree protette.** WHDLoad usa l'MMU del 68030-68060; ami68x usa quella
dell'host. `resload_ProtectRead`, `ProtectWrite` e `ProtectReadWrite`
tolgono alle pagine di 4 KB toccate dall'area l'accesso sull'host (nessuno
per la lettura, sola lettura per la scrittura). Un accesso a una di quelle
pagine fa un fault che arriva al gestore: l'istruzione x86 (un `mov`,
`movzx` o `movsx` dell'interprete) viene decodificata; se il 68000 sta
eseguendo un'istruzione e i suoi byte toccano un'area che lo vieta, è
l'eccezione "Access Fault" di WHDLoad (`TDREASON_EXCEPTION`, con l'area,
l'indirizzo e l'istruzione); altrimenti l'accesso si fa sulla pagina, tolta
la protezione per quell'istante, e il programma continua. Così gli accessi
vicini all'area (nella stessa pagina ma fuori) vanno, come con l'MMU.
Gli accessi che non sono del 68000 (il blitter, il display, il DMA audio,
le funzioni resload) non sono controllati: la protezione si spegne fino al
blocco dopo. Al massimo 16 aree, dentro BaseMem o ExpMem e non sulla
pagina dell'SSP; `ProtectRemove` vuole proprio un'area protetta prima;
altrimenti `TDREASON_ILLEGALARGS`, come in WHDLoad.

`resload_ProtectSMC` protegge l'area dalla scrittura e annota chi cambia
ogni byte (la scrittura va); un'istruzione tradotta da byte cambiati è
codice automodificante: `TDREASON_SMC`, con l'istruzione e quella che l'ha
cambiata. Non va con altre protezioni, come in WHDLoad. Come sul 68040 e
sul 68060, il prelievo delle istruzioni non è controllato.

**`ADKCON`.** Un canale che ne modula un altro (`USExVy`, `USExPy`) non si
sente; ogni sua parola dura un periodo e va nel volume (bit 6-0) o nel
periodo del canale dopo, a turno quando sono accesi tutti e due (prima il
volume). **Il filtro.** Con il LED acceso (CIA-A PA1 basso) il suono passa
da un passa-basso Butterworth a 2 poli a 3275 Hz, come su A500 e A1200.

Test:

- `tests/whd/protect.s`: accessi vicini alle aree che vanno, il blitter che
  scrive in un'area protetta, `ProtectRemove`, codice copiato prima di
  `ProtectSMC` che gira; e i casi che devono fermarlo: una scrittura, una
  lettura e un byte dentro le aree (`Access Fault`), l'area sulla pagina
  dello stack e una `ProtectRemove` sbagliata (`ILLEGALARGS`), il codice
  cambiato ed eseguito (`SMC`); anche sotto Windows (wine);
- `tests/whd/audio.s` con `tests/wavmod.py`: i periodi e i volumi a turno
  misurati nel WAV, il canale che modula muto, il filtro che arrotonda
  l'onda quadra senza cambiarne la frequenza.

## 19. Dopo M8: i chip AGA

Codice: `src/whd_display.c` (Lisa), `src/chip_custom.c` (Alice),
`src/whd_resload.c`; `src/whd_patch.c` (`resload_Relocate`).

**Quando.** Uno Slave con `WHDLF_ReqAGA`, o l'opzione `AGA` sulla riga di
comando o nei tooltype, trova un A1200: Alice in `VPOSR` ($23), Lisa in
`DENISEID` ($F8), `WHDLTAG_CHIPREVBITS_GET` = $0F, e i due registri nuovi
come dopo il reset (`BPLCON3` = $0C00, `BPLCON4` = $0011). Senza, la
macchina resta ECS e le immagini OCS/ECS non cambiano (`display.s` dà gli
stessi pixel sui due chip, tranne l'half-brite: sull'AGA è la metà esatta
del colore a 24 bit). Gli Slave più vecchi di `WHDLF_ReqAGA` (prima della
versione 13) lo dicono solo nel nome: per loro conta anche "AGA" in
maiuscolo nel nome del file dello Slave o in `ws_Name` (`OscarAGA.Slave`),
perché WHDLoad li fa girare su un A1200. L'opzione `ECS` toglie l'AGA anche
a questi, `AGA` lo dà a tutti.

**I bitplane.** Fino a 8 piani (`BPU3`), lowres, hires e super hires
(`SHRES`); `FMODE` preleva 1, 2 o 4 parole a piano. Il prelievo va a
blocchi: con `FMODE` = 3 in lowres un blocco è di 64 pixel e il DMA finisce
il blocco dopo quello in cui cade `DDFSTOP`, così $38-$D0 prende 384 pixel
e i programmi usano il modulo −8 per averne 320 (come sul chip). Lo
scorrimento di `BPLCON1` arriva a 64 pixel con i bit alti, ma non oltre un
blocco di prelievo: con `FMODE` = 1 in lowres (32 pixel) il valore 47 vale
15, come sul chip. Oscar mette proprio 47 in un fotogramma su due; prima
una fascia di 31 pixel a sinistra mostrava lo sfondo al posto del livello.
Con un prelievo largo i dati escono solo a ogni blocco intero, contando dal
posto di `DDFSTRT` = $38: il pannello di Oscar (`FMODE` = 1, da $30) si vede
quindi 16 pixel più a destra di dove il prelievo permetterebbe.

**I colori.** 256 registri a 24 bit: `BPLCON3` sceglie il banco di 32
(`BANK`) e la metà bassa dei 4 bit (`LOCT`); una scrittura senza `LOCT`
mette i 4 bit alti e copia gli stessi nei bassi, come fa Lisa. Il copper
mette in fila anche le scritture di `BPLCON3`, così l'ordine fra banco e
colori resta quello della lista. HAM8 (2 piani di controllo, 6 di dati),
HAM6 e half-brite anche a 8 piani, `KILLEHB`, `BPLAM` (lo XOR sul numero
del colore), il dual playfield a 4+4 piani con `PF2OF` (lo spostamento dei
colori del playfield 2), il bordo nero con `BRDRBLNK`, `DIWHIGH`.

**Gli sprite.** `FMODE` li fa larghi 16, 32 o 64 pixel (le parole di
controllo e di dati prelevate a 2 o 4 parole), `ESPRM` e `OSPRM` scelgono
il banco dei colori degli sprite pari e dispari, `SPRES` la risoluzione,
e il bit di posizione fine nel controllo.

**`resload_Relocate`.** Captured Dreams ha un eseguibile senza
`HUNK_END` fra un hunk e l'altro; ora, come `LoadSeg`, ogni blocco
`CODE`/`DATA`/`BSS` comincia un hunk nuovo.

I modi a 31 kHz, lo scan doubling e gli sprite nel bordo sono arrivati
dopo: §21.

Test:

- `tests/whd/aga.s`: 8 piani prelevati a 64 bit, la palette scritta a banchi
  con `LOCT`, il copper che passa a HAM8, a `BPLAM`, al dual playfield con
  `PF2OF` e al banco 3 degli sprite, uno sprite largo 32 pixel, `DENISEID`
  controllato; il fotogramma 50 controllato pixel per pixel;
- `tests/whd/display.s` con l'opzione `AGA`: la stessa immagine;
- `aga.s` senza `WHDLF_ReqAGA` (`-DNOREQ=1`): l'AGA dal nome dello Slave;
  con `ECS` lo Slave trova una Denise ECS e si ferma;
- a mano (Aminet, non in questo repository): TBL, "Captured Dreams" (A1200,
  1997): le immagini HAM8 e a 256 colori, i titoli, la musica.

## 20. Dopo M8: kickemu, il Kickstart dell'utente

Codice: `src/whd_kick.c`; la disposizione della memoria in
`src/whd_resload.c`; il lanciatore del Workbench in `src/os_dos.c`.

**Che cosa chiede lo Slave.** Gli Slave fatti con `kick13.s`, `kick31.s`
e simili (giochi e programmi che vogliono il sistema operativo) indicano
un'immagine del Kickstart: `ws_kickname`, `ws_kicksize`, `ws_kickcrc`, o
con `ws_kickcrc` = −1 una tabella di CRC16 e nomi. WHDLoad la carica da
`DEVS:Kickstarts` all'inizio della ExpMem e la riloca lì con il file
`.RTB`; lo Slave la modifica (`resload_Patch` a offset dall'inizio) e salta
al suo ingresso (`jmp (2,a0)`).

**Che cosa fa ami68x.** Lo spazio degli indirizzi è tutto suo: mette la
ExpMem a $200000, sotto i 16 MB come la fast RAM Zorro II di un A500 (la
memoria fast dello Slave segue l'immagine), e tiene una seconda copia
dell'immagine dove sta la ROM sull'Amiga ($FC0000 per 256 KB, $F80000 per
512 KB). Le due copie sono una: ciò che si scrive in una (le patch dello
Slave, `resload_Patch`, il gioco) compare subito nell'altra. L'immagine
gira così com'è, senza rilocazione e senza file `.RTB`: i suoi salti
assoluti vanno alla copia all'indirizzo della ROM, e le patch dello Slave a
offset dalla ExpMem cadono sugli stessi byte. La ExpMem sotto i 16 MB
serve agli Slave che guardano il byte alto di un indirizzo: quello di
The Secret of Monkey Island (JOTD, v3.5) legge i dati delle stanze solo da
indirizzi con il byte alto 0 o quello della ExpMem, e con la ExpMem a
$FC0000 (fast oltre $1000000, byte alto $01) non disegnava gli sfondi. Una
ExpMem oltre 8 MB, che lì non entra, torna all'indirizzo della ROM. Dopo
una tabella, `ws_kickcrc` dice quale immagine è stata caricata, come in
WHDLoad. `resload_LoadKick` (degli Slave più vecchi, prima di
`ws_kickname`) prima sposta la ExpMem a $200000, con il suo contenuto.

**Dove la cerca.** Le immagini sono dell'utente (Amiga Forever, o lette da
un Amiga): ami68x non ne contiene e non ne scarica. Le cartelle di
`AMI68X_KICKSTARTS` (separate da `;`), poi `~/.ami68x/Kickstarts`; un gioco
avviato dal Workbench di ami68x (doppio clic o Shell) riceve anche la sua
`DEVS:Kickstarts`, copiata sull'host se è su un'immagine disco (e tolta
alla fine). In ogni cartella prima il nome (maiuscole e minuscole
uguali), poi qualsiasi file della dimensione giusta con il CRC16 giusto:
così `amiga-os-130.rom` va bene per `kick34005.A500`. Le immagini cifrate
di Amiga Forever (`AMIROMTYPE1` e i dati in XOR con `rom.key`, nella stessa
cartella) e i dump con i byte di ogni parola scambiati si leggono.
Altrimenti `TDREASON_LOADKICKLOAD` (non c'è, o manca `rom.key`, con le
cartelle guardate) o `TDREASON_LOADKICKCRC` (un file con quel nome ma un
altro CRC16).

Più grandi di 512 KB no: WHDLoad stesso usa solo le immagini 1.2, 1.3 e
3.1 (la sua pagina dei requisiti), e gli Slave dei giochi CD32
(`kickcd32.s` nel pacchetto DEV) usano il 3.1 dell'A1200 con lowlevel,
nonvolatile e freeanim dentro lo Slave. Dalla macchina vogliono il joypad
CD32: §21. Uno Slave che chiede un'immagine più grande si ferma e lo dice.

Test:

- `tests/whd/kick.s` su immagini di `tests/whdkick.py`: 256 KB che non sono
  un Kickstart, con un CRC16 di $C0DE; lo Slave chiede una tabella (il
  primo nome manca), controlla `ws_kickcrc`, la ExpMem a $200000, la
  memoria fast dopo, che una scrittura nella ExpMem si legga a $FC0020 e
  una a $FC0024 nella ExpMem, poi la modifica e ci salta; il codice dell'immagine
  prende il suo indirizzo con `lea (pc)` (deve essere $FC0000), legge una
  lunga a $FC0010 e salta a $FC0200, dove la patch lo riporta nello Slave.
  Per nome, per CRC16, a parole scambiate, cifrata con `rom.key`, e con
  `-DOLD=1` uno Slave di prima che chiama `resload_LoadKick`; poi i casi che
  devono fermarlo (`rom.key` mancante, un altro CRC16, nessuna immagine);
  infine dalla Shell di ami68x con `DEVS:` sull'host e su un HDF;
- con un Kickstart vero non è provato qui: nessuna ROM nel repository né
  sulla macchina dei test. A mano, con la ROM dell'utente: North & South,
  Another World, The Secret of Monkey Island.

## 21. Dopo M8: `resload_Delta`, PAL e NTSC, i modi a 31 kHz, scan doubling, sprite nel bordo, il joypad CD32

Codice: `src/whd_resload.c` (`resload_Delta`, le opzioni), `src/whd_chips.c`
(il pennello e l'orologio), `src/whd_display.c`, `src/chip_custom.c`,
`src/whd_input.c` (il joypad).

**`resload_Delta`.** Applica un file WDelta (il formato di WDelta/WPatch di
Bert Jahn, Aminet `util/cli/WDelta.lha`) a un file del gioco: gli Slave lo
usano per trasformare una versione del gioco in quella che conoscono.
L'intestazione `WDLT` dà le lunghezze del file d'origine, di quello che
risulta e dei dati, i CRC16 dei tre e quello dell'intestazione; poi i
comandi, un byte l'uno: copia dall'origine, sostituisci (salta nell'origine
e copia dal delta), inserisci dal delta, salta, per 1-32 byte o, con il bit
7, fino a 8223. Gli errori come in WHDLoad: `TDREASON_WDLTWD` (non è un
WDelta, o è rovinato), `TDREASON_WDLTIN` (il file d'origine non è quello
per cui il delta è fatto, con i due CRC16), `TDREASON_WDLTAPPLY` (i comandi
non arrivano alla fine giusta), `TDREASON_WDLTOUT` (il risultato non ha il
CRC16 atteso). Il codice è scritto da zero sul formato: niente di WDelta è
nel repository.

**PAL e NTSC.** La macchina è PAL. Con l'opzione `NTSC` (sulla riga di
comando o nei tooltype) è NTSC: Agnus NTSC in `VPOSR` (bit 12), il 68000 a
7,16 MHz invece di 7,09, l'E clock a 715909 Hz (i CIA, `Delay`,
`WHDLTAG_ECLOCKFREQ_GET`), Paula sul colour clock NTSC,
`WHDLTAG_MONITOR_GET` = `NTSC_MONITOR_ID`, `BEAMCON0` senza il bit `PAL`,
263 righe (262 nei fotogrammi corti dell'interlace) a 60 Hz e un'immagine
di 704 x 470. L'opzione `PAL` la rimette PAL. Su tutte e due, come sui chip
ECS e AGA, il bit `PAL` di `BEAMCON0` scritto dal programma cambia le righe
del fotogramma dal fotogramma dopo (un gioco NTSC che scrive 0 su una
macchina PAL va a 60 Hz); l'orologio resta quello della macchina. Il tempo
reale di un fotogramma segue: cicli del fotogramma diviso il clock.

**I modi a 31 kHz.** Con `VARBEAMEN` in `BEAMCON0`, `HTOTAL` e `VTOTAL`
fanno la riga e il fotogramma: il productivity (`BEAMCON0` $1B88) ha 114
colour clock a riga e 525 righe, 31 kHz e circa 59 Hz. Con meno di 150
colour clock a riga l'immagine passa al super hires, una riga sullo schermo
per ogni riga del pennello, e mostra la riga fra il blanking orizzontale
(`HBSTOP`-`HBSTRT`) e le righe fra quello verticale (`VBSTOP`-`VBSTRT`, con
`VARVBEN`): il productivity dà 672 x 497. La finestra cambia dimensione con
il modo. `VPOSR` dà anche V9 e V10; il super hires (`SHRES`) c'è anche
sull'ECS, come sulla Denise ECS.

**Scan doubling (AGA).** `FMODE` `BSCAN2`: tutti i piani prendono `BPL1MOD`
sulle righe con la parità della prima riga della finestra e `BPL2MOD` sulle
altre, così ogni riga di dati si vede due volte; `SSCAN2`: ogni riga di
dati di uno sprite dura due righe.

**Sprite nel bordo.** `BRDSPRT` in `BPLCON3` (con `ECSENA` in `BPLCON0`)
mostra gli sprite anche fuori dalla finestra; si decide pixel per pixel,
come lo lascia il copper. Anche `BRDRBLNK` (il bordo nero) vale ora sull'ECS,
sempre con `ECSENA`.

**Il joypad CD32.** Un controller sull'host (o un joystick con almeno 4
tasti) è un joypad CD32 sulla porta 1: A rosso, B blu, X giallo, Y verde,
i dorsali reverse e forward, Start play. I sette tasti escono come li manda
il joypad: con `POTGO` che porta basso il pin 5 (`OUTRX` acceso, `DATRX`
spento) il joypad li ferma, e ogni fronte di salita della linea di fuoco,
pilotata dal CIA-A (`DDRA` e `PRA` bit 7), fa uscire il successivo sul pin 9
(`DATRY` in `POTGOR`, basso: premuto): blu, rosso, giallo, verde, forward,
reverse, play, poi un bit alto e bit bassi, che è come i programmi
(lowlevel.library, il `ReadJoypad.s` degli Slave CD32) distinguono un
joypad da un joystick. `resload_ReadJoyPort` dà `RJP_TYPE_GAMECTRL` con
tutti e sette i tasti; senza joypad, `RJP_TYPE_JOYSTK` come prima.

Anche un joystick semplice (o i tasti JoyKeys) risponde come un joypad
quando il programma ne legge i tasti: il fuoco è il rosso, il secondo tasto
il blu. Un joypad vero, finché non lo si legge così, è un joystick a due
tasti, quindi i giochi per joystick non vedono differenze; alcuni giochi,
come Super Street Fighter II Turbo, nella scelta del personaggio leggono
solo il joypad, e prima il fuoco non confermava. Il CIA legge il livello
del pin: un tasto premuto porta a zero la sua linea anche mentre il CIA la
pilota alta. `resload_ReadJoyPort` resta `RJP_TYPE_JOYSTK` per il joystick.

Non fatti: i segnali di sincronismo (`HSSTRT`, `VSSTRT` e gli altri) non
hanno effetto, non c'è un monitor; le righe NTSC sono tutte di 227 colour
clock (sul chip si alternano 227 e 228).

Test:

- `tests/whd/delta.s` su file scritti da `tests/whddelta.py`: un delta con
  tutti i comandi, le lunghezze lunghe e corte, confrontato con il
  risultato atteso; poi un'intestazione rovinata, un'origine sbagliata, un
  delta troncato e un CRC16 del risultato sbagliato, ognuno con il suo
  motivo d'uscita e il suo messaggio;
- `tests/whd/scan.s` (AGA): un piano con `BSCAN2` e i moduli −40 e 0, uno
  sprite con `SSCAN2`, il copper che accende `BRDSPRT` a metà schermo;
  pixel controllati;
- `tests/whd/ntsc.s`: `VPOSR`, l'E clock e il monitor, le righe di un
  fotogramma lette dal pennello, poi `BEAMCON0` con l'altro bit `PAL`; senza
  opzioni, con `NTSC`, con `NTSC PAL`, e uno che si aspetta PAL su una
  macchina NTSC (deve fermarsi); la dimensione dell'immagine;
- `tests/whd/vga.s`: lo schermo productivity dell'ECS, 525 righe lette dal
  pennello, un piano super hires a righe alterne; l'immagine di 672 x 497
  controllata pixel per pixel;
- `tests/whd/cd32pad.s`: la porta 1 letta come fanno gli Slave CD32 (10 bit
  per riconoscere il joypad, poi i 7 tasti) e con `resload_ReadJoyPort`,
  con un joypad che tiene premuti blu, giallo, forward e play, e con un
  joystick.

## 22. Dopo M8: il bit `d`, la cache di scrittura, la memoria ombra

Codice: `src/util.c` (`host_prot_get`/`host_prot_set`), `src/os_dos.c`,
`src/whd_files.c`, `src/whd_resload.c` (`resload_Control`).

**Il bit `d`.** I bit di protezione di AmigaDOS che l'host non ha (prima di
tutti `d`, "non cancellabile") restano accanto al file: nell'attributo
esteso `user.amiga.protection` su Linux e macOS, nel flusso NTFS
`file:user.amiga.protection` su Windows, come `fib_Protection` in otto cifre
esadecimali (bit 0 acceso: non cancellabile). `R` e `W` vengono sempre dai
permessi dell'host. `SetProtection` lo scrive (con 0 lo toglie), `Examine`,
`ExNext`, `ExAll` e `resload_Examine` lo mostrano, `DeleteFile` e
`resload_DeleteFile` rifiutano con `ERROR_DELETE_PROTECTED` (222), e
`resload_SaveFile` su un file protetto anche. Su un filesystem senza
attributi estesi il bit non si salva e `SetProtection` lo dice.

**La cache di scrittura.** Con `PreLoad` (e senza `NoWriteCache`) WHDLoad
tiene le scritture in memoria e le mette sul disco quando il gioco esce: un
errore si vede solo lì. ami68x scrive sempre subito; una scrittura o una
cancellazione che l'host rifiuta, con la cache accesa, non ferma il gioco:
il dato va in una copia nella cartella temporanea dell'host (che le letture
dopo trovano al posto del file, o il file manca se era una cancellazione), e
all'uscita ami68x lo dice come WHDLoad, `TDREASON_FCFLUSH` con il numero
dell'errore DOS, codice d'uscita 167. Senza cache l'errore torna al gioco
subito, come prima.

**La memoria ombra.** WHDLoad tiene una copia della parte bassa e di quella
alta di BaseMem, scambiata con quella del sistema operativo, e con
`WHDLTAG_Private8` e `Private9` dice dove finiscono; la sua suite QA salva
file a cavallo di quei confini. Qui BaseMem è un solo blocco di memoria
dell'host e niente cambia ai confini: `Private8` e `Private9` danno un
quarto e tre quarti di BaseMem (allineati a 4 KB), `Private6` e `Private7`
0, e le scritture a cavallo funzionano come le altre.

Test:

- la suite QA: 324 passate, 0 fallite, nessuna rimandata; le 17 nuove sono
  le prove 5611-5634 (salvataggi a cavallo dei confini della memoria ombra)
  e 5710-5726 (`data/protected_delete` con il bit `d` tolto, che `qa.pl`
  protegge: le cancellazioni rifiutate subito o, con `PreLoad`, alla fine
  con `FCFLUSH`). Su un filesystem senza attributi estesi le 9 del bit `d`
  sono saltate, con il motivo;
- `tests/vbcc/protezione.c` (in `tests/run_gui.sh`): `SetProtection` con
  `FIBF_DELETE` su un file dell'host, `Examine` che lo mostra, `DeleteFile`
  che fallisce con 222, poi il bit tolto e il file cancellato.

## 23. Misure: velocità, audio, `AMI68X_WHDSTATS`

Codice: `src/whd_chips.c` (`host_sync`, `whd_stats_print`),
`src/whd_paula.c` (il ring dell'audio).

**`AMI68X_WHDSTATS=1`.** All'uscita ami68x stampa su stderr: i fotogrammi, il
tempo Amiga contro quello vero, il lavoro dell'host per fotogramma (media e
massimo, contro i 20 ms di un fotogramma PAL), quante volte più veloce del
vero potrebbe andare, i fotogrammi in ritardo, il tempo di CPU, e per
l'audio la latenza (i campioni in attesa), i buchi e i campioni scartati.
Le misure partono dal primo fotogramma, senza l'avvio.

**L'audio.** L'emulazione fa i campioni di un fotogramma alla volta (20 ms),
la scheda audio li chiede a blocchi (1024 campioni, 23 ms): con il ring
quasi vuoto i due ritmi si incontravano e ne uscivano buchi, circa tre al
secondo (85 in 30 s su Oscar). Ora il suono parte, e riparte dopo un buco,
solo con tre blocchi in attesa, e la frequenza con cui il ring si riempie
segue quanto è pieno, fino all'1% in più o in meno: l'orologio della
scheda audio e quello con cui l'emulazione tiene il tempo non vanno mai
esattamente insieme (il driver fittizio di SDL va lo 0,5% più veloce).
Troppo avanti, l'eccesso si scarta. Il WAV di `AMI68X_WHDWAV` resta alla
frequenza esatta. Latenza dell'audio: 40-50 ms in media, 90 ms al più.

**Risultati.** Un processore Xeon virtuale a 2,3 GHz su Linux (una macchina
cloud, più lenta di un PC da gioco), l'interprete (il modo WHDLoad non usa
il JIT), 60 s di ogni programma in tempo reale con il video e l'audio
fittizi di SDL (`SDL_VIDEODRIVER=dummy`, `SDL_AUDIODRIVER=dummy`, che
consuma i campioni al ritmo vero), con i comandi scriptati che arrivano al
gioco:

| Programma | Lavoro per fotogramma (media / massimo) | Margine | CPU | In ritardo | Buchi nell'audio |
|---|---|---|---|---|---|
| The Addams Family | 2,5 / 12,9 ms | 7,9× | 12% | 0 | 1 (meno di 1 ms) |
| Oscar AGA | 2,6 / 8,9 ms | 7,8× | 12% | 0 | 1 (meno di 1 ms) |
| North & South (Kickstart 1.3) | 2,0 / 8,9 ms | 10× | 10% | 0 | 2 (1 ms) |
| Another World (Kickstart 1.3) | 3,7 / 16,2 ms | 5,4× | 17% | 0 | 0 |
| Rebels, "Coma" (demo 3D) | 5,1 / 22,0 ms | 3,9× (4,4× misurato con `AMI68X_WHDFAST`) | 24% | 1 (2 ms) | 0 |
| TBL, "Captured Dreams" (demo AGA) | 1,6 / 14,4 ms | 12,5× | 8% | 0 | 1 (1 ms) |

Il margine è quante volte più veloce del vero l'host potrebbe andare (20 ms
diviso il lavoro medio). Sotto Wine, con la build Windows, Oscar dà gli
stessi numeri (2,1 ms a fotogramma, 11% di CPU, nessun buco).

Test: `tests/run_whd.sh` lancia `display.s` per 50 fotogrammi con
`AMI68X_WHDSTATS=1` e controlla le righe stampate e che il tempo Amiga stia
fra il 90% e il 110% di quello vero.

## 24. Lo scorrimento fluido: vsync, l'aggancio al monitor, lo schermo intero a 50 Hz

Codice: `src/whd_display.c` (`measure`, `plan`, `present`,
`whd_display_wait`), `src/display_sdl.c` (`disp_vsync`, `disp_fullscreen`),
`src/whd_chips.c` (`host_sync`, `whd_sleep_until`).

**Il problema.** Un gioco PAL fa 50 fotogrammi al secondo (49,92 Hz), quasi
tutti i monitor ne mostrano 60. Prima ami68x copiava il fotogramma nella
finestra appena pronto, al ritmo del suo orologio, senza aspettare il
monitor: ogni fotogramma restava a schermo per uno o due refresh (16,7 o
33,3 ms) in un ordine che cambiava, e uno scorrimento a velocità costante
avanzava a scatti, con in più lo strappo a metà immagine.

**Ora.** La finestra usa un renderer SDL con la sincronia verticale
(`SDL_RENDERER_PRESENTVSYNC`) e una texture, scalata mantenendo le
proporzioni (bande nere ai lati). All'avvio ami68x misura il refresh vero
del monitor (24 presentazioni, le prime 8 scartate, la media degli
intervalli vicini alla mediana) e sceglie fra due modi:

- **Il monitor tiene il tempo.** Se il refresh è un multiplo del ritmo del
  gioco (50, 100, 150, 200 Hz per il PAL, 60 o 120 Hz per l'NTSC, entro lo
  0,8%), ogni fotogramma si mostra 1, 2, 3 o 4 volte e l'emulazione segue la
  sincronia verticale invece dell'orologio. Ogni fotogramma resta a schermo
  esattamente lo stesso tempo: lo scorrimento è liscio come sull'Amiga. Il
  gioco va allo 0,2% più veloce o più lento (50 Hz contro 49,92), come
  WHDLoad su un monitor a 50 Hz, e l'audio segue (§23).
- **L'orologio tiene il tempo.** Altrimenti (60 Hz con un gioco PAL, 75 Hz,
  144 Hz...) l'emulazione va al suo orologio e il fotogramma si presenta con
  la sincronia verticale: niente strappo, ma 50 fotogrammi su 60 refresh
  restano per forza un po' irregolari.

**Su un monitor a 60 Hz** ci sono tre vie:

1. **Lo schermo intero a 50 Hz.** `F12` o `Alt+Invio` (o l'opzione
   `FullScreen`) passano allo schermo intero e, se il monitor ha un modo a
   50 Hz (quasi tutti i monitor e i televisori HDMI ce l'hanno, alla stessa
   risoluzione del desktop), lo usano: si torna al primo caso, liscio. Senza
   un modo a 50 Hz lo schermo intero resta quello del desktop. Il refresh si
   misura di nuovo a ogni cambio.
2. **`Blend`.** Con l'opzione `Blend` ami68x presenta a ogni refresh
   l'immagine fra gli ultimi due fotogrammi, mescolati secondo dove cade il
   refresh nel tempo del fotogramma: a ogni refresh l'immagine avanza di 5/6
   di fotogramma, sempre uguale, invece di 1, 0, 1, 1, 1, 1... Il movimento è
   uniforme, ma gli oggetti in moto hanno una leggera scia (due immagini
   sovrapposte). Mescola in avanti, quindi non aggiunge ritardo. Il
   fotogramma dopo si comincia subito dopo l'ultimo refresh che cade prima
   della sua ora.
3. **Un monitor a refresh variabile** (G-Sync, FreeSync, VRR) mostra ogni
   fotogramma quando arriva: anche senza opzioni i fotogrammi restano a
   schermo 20 ms ciascuno.

Se le presentazioni smettono di aspettare (finestra ridotta a icona,
coperta, un driver senza sincronia) ami68x se ne accorge dopo 10
fotogrammi e torna all'orologio; ridà la misura quando la finestra torna
visibile. `AMI68X_WHDVSYNC=0` toglie l'aggancio (resta l'orologio).

**Le attese.** Su Windows `Sleep` (e il `nanosleep` di mingw che ci passa)
conta i millisecondi interi arrotondati per difetto: ogni attesa del ritmo
finiva fino a 1 ms prima. `whd_sleep_until` aspetta fino a un istante del
clock dell'host con un timer ad alta risoluzione (Windows 10 1803 e dopo),
altrimenti `Sleep` fino a 2 ms prima e poi cedendo la CPU.

**Misure** con un monitor simulato (`AMI68X_WHDFAKEVSYNC`, sotto), Oscar
per 2500 fotogrammi: a 50 Hz il gioco si aggancia, 0 refresh persi, ogni
fotogramma 20,00 ms a schermo (deviazione standard 0,09 ms), audio senza
buchi; a 100 Hz ogni fotogramma 2 refresh; a 60 Hz senza `Blend` i
fotogrammi restano 16,7 o 33,3 ms (deviazione 6,7 ms), con `Blend`
l'immagine avanza di 0,832 fotogrammi a ogni refresh (deviazione 0,008).

**Per le prove** (non servono a giocare):
`AMI68X_WHDFAKEVSYNC=hz` simula un monitor a quel refresh (anche senza
finestra), `AMI68X_WHDPRESLOG=file` scrive una riga per presentazione
(millisecondi, fotogramma, peso della miscela su 256). Con
`AMI68X_WHDSTATS=1` (§23) le righe `display:` dicono il refresh misurato, il
modo, quante volte si mostra ogni fotogramma e i refresh persi.

Test: `tests/run_whd.sh` lancia `display.s` per 150 fotogrammi su un monitor
simulato a 50 Hz (si aggancia, un fotogramma nuovo ogni 20 ms, uno per
refresh), a 100 Hz (ogni fotogramma 2 volte), a 60 Hz (l'orologio) e a
60 Hz con `Blend` (0,832 fotogrammi per refresh, regolare);
`tests/whdpres.py` controlla il registro delle presentazioni.

## 25. La barra della finestra e gli stati salvati

In cima alla finestra del gioco c'è una barra con sei pulsanti:
**Salva stato**, **Carica stato**, **Schermo intero (F12)**, il filtro e
il formato dell'immagine, **Filtro: HD** e **Formato: pieno** (§28), e la velocità della CPU, **CPU: A500**, **CPU: Auto** o **CPU: x4
(Turbo)** (§26); un settimo, **Colori: originali** / **Colori: fermi**,
compare per i giochi che fanno lampeggiare un colore degli sprite (§27).
In una finestra stretta la barra va su più righe. In schermo
intero la barra non c'è: `F12` (o `Alt+Invio`) torna alla finestra. Un
clic sulla barra non va al gioco e non prende il mouse; se il gioco ha
già il mouse, `F11` lo libera per arrivare ai pulsanti. A destra della
barra un messaggio dice per qualche secondo com'è andata ("Stato 2
salvato", "file dello stato rovinato"...), o in fondo all'immagine se lì non
c'è posto; lo stesso messaggio va su stderr.

**I sei slot e il pannello** (`src/whd_panel.c`). «Salva stato» e «Carica
stato» aprono sotto il pulsante un pannello con i sei slot: numero,
miniatura, data e ora; quelli vuoti lo dicono, l'ultimo usato è segnato.
Mouse, frecce e `Invio`, `1`-`6`, `Esc`, o il joypad (croce, rosso sì, blu
no); un clic fuori chiude, uno sull'altro pulsante passa all'altro
pannello. In uno slot vuoto si salva subito; sostituire uno stato e
caricarne uno chiedono prima, nel pannello. In una finestra troppo piccola
per le miniature gli slot diventano un elenco di righe; in una grande il
pannello si ingrandisce di un numero intero di volte. A schermo intero, dove
la barra non c'è, o con il mouse preso dal gioco, `Maiusc+F12` apre Salva e
`Maiusc+F11` Carica: `F11` e `F12` sono già della finestra e su un Amiga non
esistono, quindi ai giochi non manca nessun tasto.

Mentre il pannello è aperto il gioco è fermo fra due fotogrammi
(`panel_run` in `whd_display.c`): il tempo emulato non va avanti e
l'immagine resta, più scura, disegnata una volta sola dal suo filtro; il
suono tace perché non arriva più niente. Tasti e clic sono del pannello: al
gioco arriva solo il rilascio di ciò che aveva visto premere, e un tasto
premuto nel pannello non è suo finché non torna su. Il disegno passa da
`disp_ui` (`display_sdl.c`), sopra l'immagine alla fine di ogni present,
quindi vale con ogni filtro e formato.

**La ripresa all'avvio.** Se il gioco ha uno stato che si può caricare,
prima che lo Slave parta ami68x chiede «Riprendere dall'ultimo stato
salvato?», con la miniatura e la data. La casella «Fai sempre così per tutti
i giochi» scrive la risposta in `~/.ami68x/whdload.prefs` (`Resume=Yes` o
`Resume=No`); si cambia nella finestra delle impostazioni (chiedi, riprendi,
dall'inizio), e l'opzione `Resume=Ask|Yes|No` (tooltype o riga di comando)
vale più del file. L'ultimo stato è il più recente dei sei per la data
scritta nel file, controllato per intero: se è rovinato si prende quello
prima. Senza finestra non chiede niente. Lo stato si carica prima della
prima istruzione dello Slave, con la macchina già pronta. Ciò che lo Slave
aveva fatto dal lato dell'host lo rifà il caricamento: dopo
`resload_LoadKick` la ExpMem va al suo posto e l'immagine del Kickstart
torna anche all'indirizzo della ROM (la misura è nel file; per gli stati di
prima si legge nell'immagine).

**Lo stato** è la macchina com'è fra due blocchi di istruzioni, dove i
registri del 68k sono tutti in `g_cpu` e nessuna funzione resload è a
metà (`src/whd_state.c`): la memoria che lo Slave raggiunge (BaseMem, la
torre resload e i dati privati di WHDLoad, lo Slave, la ExpMem, anche al
posto della ROM con kickemu), la CPU, e lo stato di ogni parte della
macchina, che ogni modulo dà come una lista di campi a `whd_sio`: registri
dei chip custom (`chip_custom.c`), orologio, raggio e CIA (`whd_chips.c`),
copper, sprite e palette (`whd_display.c`), i quattro canali di Paula
(`whd_paula.c`), i contatori del mouse e il joypad CD32 (`whd_input.c`).
Il joystick, i tasti e i pulsanti restano come li ha l'host in quel
momento; i tasti in coda si buttano, e il ritmo dei fotogrammi riparte da
adesso.

**Il file** sta accanto allo Slave, con il suo nome e `.state`
(`OscarAGA.Slave` → `OscarAGA.state`, lo slot 1; gli altri
`OscarAGA.2.state` ... `OscarAGA.6.state`): resta fra una partita e l'altra.
Un gioco lanciato da un'immagine disco gira su una copia (§17), e alla
fine i file nuovi tornano sull'immagine, quindi anche lo stato. Le pagine
tutte uguali si scrivono con un byte: Oscar AGA fa 1,3 MB, North & South
700 KB. Si scrive su un file temporaneo e poi si rinomina, quindi un
errore non rovina lo stato di prima. Lo stato è per questa versione di
ami68x e per questo Slave: l'intestazione dice la versione, la misura dei
campi, un hash dello Slave, BaseMem, ExpMem e la macchina (AGA, NTSC,
FullChip); uno stato di un altro gioco, di un'altra versione o rovinato
viene rifiutato prima di cambiare qualcosa, e il gioco va avanti. Uno
stato salvato prima di `resload_LoadKick` sposta la ExpMem dove era. Dopo
lo stato, in coda, ci sono la miniatura (al massimo 256 x 192, la parte di
quadro che si vede) e 40 byte con la data, una somma di controllo e le
misure: il pannello legge solo l'inizio e la fine dei sei file. Gli stati di
prima, senza questa coda, si caricano come sempre; il pannello mostra la
data del file e «senza immagine».

Non fanno parte dello stato i file che il gioco ha scritto da sé
(punteggi, i suoi salvataggi). Mentre il gioco usa `resload_Protect*`
(§18) lo stato non si salva: le aree protette vivono nelle pagine
dell'host.

**Per le prove**: `AMI68X_WHDSTATE=30:s,200:l` salva al fotogramma 30 e
carica al 200 (ognuno una volta: caricando, il conto dei fotogrammi torna
indietro); `s2` e `l2` scelgono lo slot. `AMI68X_WHDSTATEFILE=file` usa un
altro file (per gli slot dopo il primo, con il numero prima
dell'estensione). `AMI68X_WHDUI=[fotogramma:]passo,...` prova pannello e
domanda anche senza schermo (`SDL_VIDEODRIVER=dummy`): i passi, uno dopo
l'altro, sono eventi simulati (`tool=0` un clic sul primo pulsante della
barra, `click=x/y`, `key=Return`, `key=Shift+F12`, `size=300x330`) o
`shot=file.bmp`, la finestra com'è con il pannello sopra. Un pannello che
aspetterebbe per sempre si chiude come con `Esc`.
`AMI68X_SETTINGSSHOT=file.bmp` salva la finestra delle impostazioni e
chiude. Per esempio
`AMI68X_WHDUI="200:tool=0,shot=salva.bmp,key=2"` salva nello slot 2.

Test: `tests/run_whd.sh` lancia `tests/whd/state.s` (il VBL conta i
fotogrammi nella ExpMem e colora lo schermo con il conto, `Custom1` e il
timer A del CIA-A; il ciclo principale conta in D5 e lo scrive in una
copper list): salva al fotogramma 30 con `Custom1=0`, poi in un'altra
partita con `Custom1=1` carica al fotogramma 10, e il fotogramma 60 è
uguale a quello della prima e diverso da quello senza stato. Uno stato
che manca, troncato, di un'altra versione o di un altro Slave non cambia
niente. Poi due slot con due partite diverse, uno stato senza coda, `Resume=`
come opzione e nel file, uno stato rovinato che non viene ripreso; e il
pannello con eventi simulati: slot vuoto, conferma accettata e rifiutata,
tasti che non arrivano al gioco (dopo la pausa i fotogrammi sono quelli di
una partita senza), l'elenco nella finestra piccola, la domanda all'avvio
con le sue tre risposte. `tests/whd/statekick.s` riprende uno stato salvato
dopo `resload_LoadKick`. A mano, con i giochi veri: lo stato salvato in una partita e
caricato in un'altra dà, 150 fotogrammi dopo, un'immagine identica byte
per byte (Oscar AGA, North & South, The Addams Family).

## 26. `Turbo`: un 68000 più veloce

Nel modo WHDLoad la CPU è un 68000 a 7,09 MHz con i tempi del manuale
(§23, `src/cputime.c`), come su un A500. Alcuni giochi su un A500 vanno
a scatti perché la CPU non ce la fa: The Secret of Monkey Island disegna
ogni immagine con la CPU (da chunky a planare) e su un A500 ne fa circa 6
al secondo, mentre la sua animazione ne prevede fino a circa 15. Su un
Amiga più veloce (un A1200, una scheda acceleratrice) gli stessi giochi
sono fluidi.

**L'opzione `Turbo`** (tooltype o riga di comando) fa la CPU 4 volte più
veloce, `Turbo=2` ... `Turbo=8` quante volte si vuole; `Turbo=1` è l'A500.
I chip restano al loro tempo, come con una scheda acceleratrice: i
fotogrammi durano 20 ms, i timer dei CIA, il blitter, l'audio e i
fotogrammi del raggio non cambiano; il 68000 fa più istruzioni in quel
tempo. In `whd_tick` (`src/whd_chips.c`) i cicli delle istruzioni si
dividono per il fattore prima di diventare tempo emulato (il resto si
tiene per il blocco dopo, così niente si perde).

**Turbo automatico** (`Turbo=Auto`, o `CPU: Auto` sulla barra): la CPU
va a 4 volte (o a quanto dice `Turbo=N`, se data) solo quando il gioco è
in ritardo, e torna quella di un A500 quando il gioco è tranquillo. A ogni
fotogramma `turbo_frame` (`src/whd_chips.c`) guarda se nel fotogramma
prima la CPU ha aspettato: un `STOP`, `resload_Delay`, o lo stesso blocco
eseguito tre volte di fila con i registri uguali o dopo aver letto
`DMACONR`, `VPOSR`, `VHPOSR`, `INTENAR`, `INTREQR` o un CIA (il ciclo che
aspetta il raggio o il VBL). Un fotogramma senza attesa è "in ritardo".
Più veloce se negli ultimi 100 fotogrammi il gioco ha aspettato almeno
una volta (cioè ha un ritmo da tenere) e negli ultimi 25 è stato in
ritardo almeno una volta; altrimenti A500. Così un caricamento o un ciclo
che conta senza aspettare non accende il Turbo, e una scena che il gioco
fa in tempo torna subito all'A500.

**Il pulsante** sulla barra (§25) passa in giro `CPU: A500` →
`CPU: Auto (A500)` / `CPU: Auto (x4)` (tra parentesi la velocità di quel
momento) → `CPU: x4 (Turbo)` → `CPU: A500`, mentre si gioca, senza
ripartire. Un messaggio sulla barra dice la scelta. **La scelta si
ricorda per ogni gioco**: va nel file `<Slave>.ami68x` accanto allo
Slave (per Monkey Island `SecretOfMonkeyIslandIt.ami68x`, una riga
`Turbo=Auto`), che si legge alla partenza dopo. Le opzioni `Turbo`,
`Turbo=N`, `Turbo=Auto` e `NoTurbo` (A500) valgono più del file. Lo stato
salvato non contiene la scelta.

Misure su Monkey Island (immagini diverse al secondo, nella stessa parte
dell'introduzione): A500 5,8; `Turbo=2` 12,3; `Turbo=3` 15,6; `Turbo` 15,3
(il gioco non ne fa di più). Il lavoro dell'host sale poco: da 2,1 a 3 ms
per fotogramma in media su 20.

Con `Turbo=Auto`, sui primi fotogrammi (fotogrammi più veloci di un
A500): Monkey Island 8570 su 9000, North & South 2700 su 3000, Oscar
1596 su 3000, The Addams Family 571 su 3000.

**Perché non è il valore predefinito.** Molti giochi fanno un passo per
ogni immagine disegnata: se la CPU è più veloce disegnano più immagini e
il gioco va più veloce di un A500. Con `Turbo=Auto` le introduzioni di
North & South e di Oscar vanno avanti più in fretta che su un A500 (al
fotogramma 2900 sono più avanti), e North & South costa all'host da 1,7 a
circa 9 ms per fotogramma. Lo stesso per un gioco che conta il tempo con i
cicli della CPU (pochi: gli Slave di solito lo correggono). Monkey Island
invece segue il VBL: più veloce è solo più fluido. Per questo si parte
come un A500 e la scelta si fa gioco per gioco, una volta sola.

**Nemmeno i giochi AGA** partono più veloci da soli: sono fatti per un
A1200, ma Oscar AGA con `Turbo=2` (circa un A1200, 68020 a 14 MHz) fa
la sua introduzione a ritmo doppio, e va bene come un A500; Zool AGA
invece come un A500 perde immagini e vuole `Turbo`. **I giochi noti**
partono alla velocità provata: un elenco in `src/whd_resload.c`
(`known_games`), riconosciuti dal nome del file dello Slave (senza
estensione) o da `ws_Name`, in minuscolo e senza spazi, `_` e `-`. Per
ora `zoolaga` (Zool AGA): `Turbo`; `civilization(aga)` (Civilization AGA):
`Turbo=8`, perché come un A500 crea il mondo in circa 4 minuti. Le opzioni e il file `.ami68x` del
gioco valgono più dell'elenco.

Test: `tests/whd/turbo.s` conta i fotogrammi con il VBL e i giri di un
ciclo in 10 fotogrammi (44378 su un A500: 32 cicli a giro, più il VBL) e
controlla che con `Custom1=N` siano N volte tanti, entro il 5 %. Con
`Custom2=0` prima aspetta 3 fotogrammi (un ciclo che non cambia i
registri), poi conta senza aspettare: è un gioco in ritardo; con
`Custom2=1` non aspetta mai. 13 casi: senza opzione, anche con
`Custom2=1`; `Turbo` (4), `Turbo=2`, `Turbo=8`, `Turbo=1`; `Turbo=Auto`
in ritardo (4 volte) e senza attese (A500); `Turbo` senza `Custom1=4`
deve fallire, `Turbo=9` viene rifiutata; il file `turbo.ami68x` con
`Turbo=Auto` e con `Turbo=2`, e `NoTurbo` che vale più del file.

## 27. `SteadyColors`: lo sfondo che lampeggia con il puntatore

Su un Amiga i colori degli sprite sono i registri 16-31, gli stessi dei
colori 16-31 del playfield quando ci sono cinque bitplane. The Secret of
Monkey Island (Amiga) disegna le stanze con i colori 16-31 e il suo
puntatore a croce è lo sprite 0, colore 17. A ogni fotogramma il gioco
scrive in `COLOR17` il colore del puntatore, che cicla bianco, bianco,
grigio, grigio scuro (la tabella 15, 15, 7, 8 della sua palette), sopra
il colore 1 della stanza (nero o blu scurissimo, scritto quando la stanza
si carica). Così in ogni stanza i pixel di quel colore (contorni di corde,
tetti, lampioni, visi) pulsano insieme al puntatore. È quello che fa il
gioco su un Amiga: il codice è del gioco e lo sprite non ha altri colori
da usare.

**L'opzione `SteadyColors`** (tooltype o riga di comando, `NoSteadyColors`
per toglierla) tiene fermo lo sfondo: per un registro 16-31 che il gioco fa
ciclare, l'immagine usa l'ultimo valore che non fa parte del ciclo, mentre
gli sprite vedono il ciclo (il puntatore continua a lampeggiare). Un
valore è del ciclo quando il registro ci torna per due volte, ogni volta
entro 100 fotogrammi da quando l'ha lasciato. Ogni registro si segue a
parte per ogni `MOVE` del copper che lo scrive (una lista può scriverlo
più volte in un fotogramma, come quelle di Monkey Island) e per la CPU
(`steady_write` in `src/whd_display.c`). Non con l'AGA.

**Il pulsante** `Colori: originali` / `Colori: fermi` compare sulla barra
(§25) la prima volta che il gioco fa ciclare un colore degli sprite (in
Monkey Island verso il fotogramma 1244, quando appare il puntatore), o
dall'inizio se l'opzione è accesa. La scelta si ricorda nel file
`<Slave>.ami68x` del gioco (una riga `SteadyColors=1`), come quella della
CPU (§26); le opzioni valgono più del file.

Un gioco che fa ciclare un colore 16-31 per l'acqua o il fuoco con
l'opzione accesa lo vedrebbe fermo: per questo è spenta di base e si
sceglie gioco per gioco. Senza l'opzione l'immagine è identica a prima
(verificato su Monkey Island e Oscar, fotogramma per fotogramma).

Test: `tests/whd/steady.s` disegna con cinque bitplane il colore 17 nelle
prime 100 righe e il colore 1 sotto, con lo sprite 0 davanti; il VBL
scrive il colore 17 nella lista del copper: `$00B` per 10 fotogrammi, poi
il ciclo del puntatore. Al fotogramma 50: senza opzione lo sfondo è bianco
come lo sprite; con `SteadyColors`, e con il file `steady.ami68x`, lo sfondo
resta `$00B` e lo sprite bianco; `NoSteadyColors` vale più del file.

## 28. Filtri e formato: l'immagine sullo schermo grande

Il quadro del modo WHDLoad è largo 704 pixel e alto 568 (PAL): tutta
l'area che un televisore mostra, bordo compreso, a due pixel per pixel
lores e due righe per riga. Messo a schermo intero su un monitor 16:9
resta un rettangolo al centro, con il bordo nero del gioco intorno e le
bande nere del monitor ai lati; e scalato in modo lineare viene sfumato.
Due pulsanti sulla barra (§25), e le opzioni con lo stesso nome, scelgono
come il quadro va nella finestra o sullo schermo. Il quadro in sé non
cambia: gli screenshot di `AMI68X_WHDSHOT`, gli stati e i test vedono
quello di sempre.

**Il formato** (`Fit=Stretch|Zoom|Frame`, il pulsante **Formato:
pieno / originale / zoom**; di base *pieno*):

- *originale*: tutto il quadro, con il bordo e con le sue proporzioni;
- *zoom*: solo l'immagine del gioco, con le sue proporzioni. L'immagine è
  dove la finestra di visualizzazione dell'Amiga (`DIWSTRT`/`DIWSTOP`)
  mostra i bitplane con il loro DMA acceso, e solo dove il prelievo porta
  dei dati (la finestra di Toki ha 32 pixel vuoti a sinistra). Conta
  l'unione degli ultimi 100-200 fotogrammi: cresce subito, e si stringe
  solo quando un'immagine più piccola resta per 100-200 fotogrammi. A un
  cambio di scena invece si riparte da capo, così l'immagine nuova è a
  posto dal primo fotogramma: quando il quadro è tutto di un colore, o
  quando l'immagine cambia misura e quasi tutto il suo contenuto insieme
  (`box_scene` in `src/whd_display.c`; `AMI68X_WHDBOX=1` scrive ogni
  cambio, per i test). Il bordo nero sparisce e l'immagine
  occupa tutta l'altezza; su un monitor 16:9 un'immagine 4:3 lascia
  ancora due bande ai lati;
- *pieno*, il predefinito: la stessa immagine, stirata su tutta la
  finestra o tutto lo schermo, senza bande (su un 16:9 i pixel diventano
  più larghi; nella finestra, che ha già la forma del quadro, quasi non
  si vede).

**Il filtro** (`Filter=HD|Ultra|Super|CRT|Sharp|Smooth|Soft`, il pulsante
**Filtro: HD / ultra / CRT / nitido / liscio / morbido / super**; di base *HD*):

- *super*: una via di mezzo fra morbido, liscio e nitido
  (`super_make` in `src/display_sdl.c`). Sui pixel dell'immagine (quelli
  lores quando ogni pixel è largo due), una riga per riga del gioco:
  1. il dithering si fonde, come su un televisore: un pixel di una
     scacchiera (i quattro vicini di un colore, le diagonali del suo), di
     colonne alterne o di righe alterne (gli stessi cinque in fila e le
     righe o colonne accanto) prende metà del colore dei vicini. Una riga
     di testo spessa un pixel non è nessuna di queste e resta netta;
  2. Scale2x a metà forza: un angolo dove due vicini sono uguali prende
     metà del loro colore, non tutto, così gli scalini si ammorbidiscono
     senza diventare bolle tonde; i confronti sono sui colori del gioco,
     quindi una scacchiera non sembra un bordo;
  3. la GPU lo ingrandisce di un numero intero con il più vicino e poi lo
     scala in modo lineare dove va, come nitido: bordi puliti.
- *HD*, il predefinito: l'immagine 4 volte più grande con i contorni ricostruiti
  (`src/hd_scale.c`), poi scalata dalla GPU in modo lineare dove va. Sui
  pixel dell'immagine (lores quando ogni pixel è largo due), il dithering
  si fonde come in *super*; poi ogni pixel diventa 4 x 4 e per ciascuno
  dei suoi quattro angoli i pixel intorno decidono se un bordo lo taglia:
  si pesano le differenze di colore lungo le due diagonali che passano di
  lì (luminosità prima, poi tinta), e quando il bordo corre lungo una più
  che attraverso, l'angolo è tagliato da una linea e la parte oltre prende
  il colore del vicino. La linea è a 45 gradi, o più piatta (2:1) o più
  ripida (1:2) quando i pixel successivi lungo di essa sono d'accordo:
  gli scalini diventano rette, le curve tonde, le zone piatte restano
  nette. Il taglio è antialiasato (16 campioni per sottopixel). Nessun
  dettaglio viene inventato: i contorni che il grafico ha disegnato si
  vedono lisci alla risoluzione dello schermo. L'idea di pesare le due
  diagonali è quella che descrive la famiglia di filtri xBR; il codice è
  di ami68x. Lo fa la CPU, a bande di righe su più core (tutti meno uno,
  che resta all'emulazione, al massimo 8): circa 4,5 ms a fotogramma per
  un'immagine lores su un core solo, poco più di 2 su quattro. Così il
  gioco, e il suo suono, non restano indietro;
- *ultra*, solo su Windows: tutto lo fa la scheda grafica, con Direct3D 11
  (`src/gpu_d3d11.c`, i passi in `src/ultra/*.hlsl`). Prima i colori, sui
  pixel dell'immagine: il dithering si riconosce e si fonde, i bordi già
  sfumati dal grafico tornano netti, le fasce di tinte vicine (i cieli)
  diventano una sfumatura. Poi i contorni, direttamente ai pixel della
  finestra: per ogni pixel si decide dove passa il bordo fra i colori vicini,
  lo si segue lungo gli scalini e lo si disegna antialiasato. Infine una luce
  leggera segue le sfumature e dà volume. Il codice è di ami68x, scritto da
  zero. Il renderer di SDL è quello Direct3D 11, e il filtro disegna nella
  sua finestra con uno stato tutto suo (`SwapDeviceContextState`), quindi la
  barra e i pannelli vanno come con gli altri.
  Misurato a 1536 x 864 su una grafica Intel integrata: da 3,4 a 9,1 ms a
  fotogramma. Se in media ne servono più di 11, o se i fotogrammi restano in
  ritardo per due secondi (`whd_display_late`), il filtro fa meno: prima
  disegna al massimo a 4 volte l'immagine e lascia l'ultimo ingrandimento
  alla scheda, poi fa solo i contorni, poi lascia il posto a HD. Va in HD
  anche dove Direct3D 11 non c'è, e su Linux e macOS. Punti deboli: il
  fogliame fitto (The Settlers) diventa a scaglie, le scritte e i dettagli
  piccoli prendono bordi strani. Per i test: `AMI68X_GPULOG=1` scrive i
  tempi, `AMI68X_ULTRA=1`...`3` fissa il livello, `AMI68X_ULTRAMS=` la soglia.
  Chi cambia un `.hlsl` lancia `tools/ultra-shaders.py` su Windows e mette
  nel commit anche `ultra_d3d11.inc`: la build di Windows si fa su Linux, dove
  il compilatore degli shader non c'è;
- *nitido*: ogni pixel ingrandito di un numero intero di
  volte con il più vicino, fino ad avere almeno la misura di dove va, poi
  scalato lì in modo lineare (una texture di destinazione della GPU):
  pixel quadrati con bordi netti, e nessuna colonna più larga delle altre
  quando la misura non è un multiplo. Lo fa la GPU;
- *CRT*: le righe e la morbidezza di un televisore. Ogni riga del gioco
  diventa da 2 a 6 righe, quante ne stanno nell'altezza: chiare al centro
  (1 - 0,25 t²) e una scura in basso, più chiara dove la riga è luminosa
  (il fascio di elettroni è più largo), tutto un po' più luminoso (x1,2).
  In orizzontale ogni pixel si mescola con i vicini, [1 4 6 4 1] / 16:
  il dithering si fonde nei colori che voleva dare, come su un Amiga
  attaccato alla TV (l'erba di Cannon Fodder). Lo fa la CPU (`crt_make`
  in `src/display_sdl.c`), poi la GPU lo scala;
- *liscio*: i bordi dei pixel arrotondati con Scale2x (EPX: un pixel
  diventa quattro, e un angolo prende il colore di due vicini che sono
  uguali), due volte per un'immagine lores, una per una hires; i colori
  restano quelli del gioco. Arrotonda molto: va bene con i contorni netti,
  sulle immagini molto retinate fa dei disegnini. Lo fa la CPU
  (`smooth_make`);
- *morbido*: scalato in modo lineare, sfumato, com'era prima.

Il costo, misurato qui per un'immagine di 640 x 500: CRT da 0,8 a 1 ms a
fotogramma, super 1,3 ms, liscio 2,4 ms, su 20 ms di un fotogramma PAL; nitido e
morbido solo la GPU. Il gioco non rallenta.

Il mouse segue la parte mostrata: le posizioni nella finestra tornano
pixel del quadro attraverso il ritaglio e la scala, e i movimenti del
mouse preso dal gioco si contano nello stesso modo (North & South).

**I due pulsanti valgono per il gioco in corso**, e il filtro resta di quel
gioco: va nel suo file `<Slave>.ami68x` (una riga `Filter=Ultra`), come la
CPU (§26). Scegliere di nuovo il filtro di tutti i giochi toglie la riga.
Nel file c'è solo quello che si è scelto in quel gioco. La scelta di base di
tutti i giochi (da ami68x, dal Workbench, dalla riga di comando) sta in
`~/.ami68x/whdload.prefs` (su Windows
`%USERPROFILE%\.ami68x\whdload.prefs`), righe `Filter=` e `Fit=`, scritto
dalla finestra delle impostazioni di ami68x (un doppio clic su ami68x,
vedi il README), con `Resume=` (§25); senza file, *HD* e *pieno*. Le opzioni valgono più
dei due file, e con `FullScreen=Yes` i giochi partono a schermo intero, come
con l'opzione `FullScreen`. (Prima i pulsanti scrivevano il file: un clic
per prova cambiava tutti i giochi dopo.) In schermo intero la barra non c'è: si
sceglie nella finestra, poi `F12`.

**La barra** va su più righe quando i pulsanti non ci stanno, e un
messaggio che non entra nell'ultima riga compare su una striscia scura
in fondo all'immagine.

Test: `tests/run_whd.sh` lancia `steady.slave` senza opzioni (HD,
pieno), con un `whdload.prefs` (`Filter=Soft`, `Fit=Zoom`), con
`Filter=Smooth` sopra il file, con `Filter=sharp Fit=frame`, con un valore
sbagliato (l'uso, uscita 20) e con `FullScreen=Yes` nel file; il fotogramma 50 è sempre lo stesso; poi
preme il pulsante del filtro e guarda che il gioco lo ricordi, insieme a
quello che il suo file diceva già. A mano:
Cannon Fodder CD32 in una finestra di 1920 x 1080 con i quattro filtri e i
tre formati, Oscar AGA con lo zoom, la barra su due righe in una finestra
di 600 pixel e un clic sul formato (Xvfb); su Windows (Wine) il file in
`%USERPROFILE%\.ami68x` letto, e un clic sul filtro che non lo scrive. *Ultra*,
che nella suite è sempre HD, è provato a mano su Windows.
