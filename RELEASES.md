# ami68x — note di rilascio / release notes

Per ogni versione le note in italiano e in inglese. / For every release, the notes in Italian and in English.

## v0.2.40

### Italiano

Novità:
- Giochi WHDLoad: **nuovo filtro «ultra»**, solo su Windows. La scheda grafica ridisegna l'immagine del gioco: contorni lisci, cieli a strisce che diventano sfumature, un po' di luce che dà volume. Rende meglio con figure grandi e colori pieni (Superfrog, Oscar); fogliame fitto e scritte piccole possono peggiorare. Se la scheda non ce la fa, il filtro si alleggerisce da solo e poi passa a HD.
- Giochi WHDLoad: **ogni gioco ricorda il suo filtro**. Quello scelto con il pulsante «Filtro» durante una partita torna la volta dopo, solo in quel gioco.
- Giochi WHDLoad: **il filtro di base è ora HD**, che ricostruisce i contorni; prima era «super». Chi ha già salvato le impostazioni tiene il suo e lo cambia da lì.

Correzioni:
- Workbench: **ogni ami68x aperto ha la sua `RAM:`**. Avviando da un disco un secondo ami68x mentre il primo era ancora aperto, la `RAM:` del primo veniva svuotata e i file che c'erano si perdevano. A ogni avvio la `RAM:` resta vuota, come su un Amiga appena acceso.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad games: **a new filter, "ultra"**, on Windows only. The graphics card redraws the game's picture: smooth contours, banded skies turned into gradients, a little light that gives volume. Best with big figures and solid colours (Superfrog, Oscar); thick foliage and small lettering may look worse. If the card cannot keep up, the filter does less by itself, then gives way to HD.
- WHDLoad games: **each game remembers its filter**. The one chosen with the "Filter" button while playing is back next time, in that game only.
- WHDLoad games: **the default filter is now HD**, which rebuilds the edges; it was "super". Those with saved settings keep theirs, and change it there.

Fixes:
- Workbench: **every open ami68x has a `RAM:` of its own**. Starting a second ami68x from a disk while the first was still open emptied the first one's `RAM:`, and the files in it were lost. `RAM:` is still empty at every start, as on an Amiga just switched on.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.39

### Italiano

Novità:
- Giochi WHDLoad: **sei slot per gli stati salvati**. «Salva stato» e «Carica stato» aprono un pannello con immagine, data e ora di ogni slot, con il gioco in pausa; prima di sostituire uno stato o di caricarne uno chiede conferma. A schermo intero `Maiusc+F12` salva e `Maiusc+F11` carica. Gli stati già salvati restano validi.
- Giochi WHDLoad: **riprendere da dove si era rimasti**. Quando un gioco ha uno stato salvato, all'avvio ami68x chiede se riprendere da lì; con la casella «Fai sempre così per tutti i giochi» non lo chiede più (si cambia nelle Impostazioni, o con `Resume=Ask|Yes|No`).
- Workbench: **MagicMenu funziona**. Quando è attivo, i menu del Workbench e dei programmi seguono le sue preferenze: a tendina o a comparsa, aspetto, colori, ombra, uso dei tasti. Usa, Salva e Prova hanno effetto subito. Exchange elenca, disattiva e rimuove le commodity.

Correzioni:
- Workbench: **la risoluzione scelta in ScreenMode vale subito**, con Usa e con Salva, senza riavviare, e i modi danno grandezze diverse (prima molti davano lo stesso risultato). Su Windows con lo schermo al 125% o al 150% il Workbench usa i pixel veri dello schermo.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad games: **six slots for the saved states**. "Save state" and "Load state" open a panel with each slot's picture, date and time, the game paused; it asks before replacing a state or loading one. In full screen `Shift+F12` saves and `Shift+F11` loads. States saved before still work.
- WHDLoad games: **go on from where you were**. When a game has a saved state, ami68x asks at the start whether to resume from it; with the box "Always do this, for every game" it asks no more (to change it: the Settings, or `Resume=Ask|Yes|No`).
- Workbench: **MagicMenu works**. While it is active, the menus of the Workbench and of programs follow its preferences: pull-down or pop-up, look, colours, shadow, buttons. Use, Save and Test take effect at once. Exchange lists, disables and removes commodities.

Fixes:
- Workbench: **the resolution chosen in ScreenMode applies at once**, with Use and with Save, with no restart, and the modes give different sizes (many used to give the same result). On Windows with the display at 125% or 150% the Workbench uses the display's real pixels.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.38

### Italiano

Correzioni:
- WHDLoad: **l'immagine non si assesta più a inizio livello**. Con il formato «pieno» o «zoom», qualche secondo dopo un cambio di schermata il gioco si spostava e si allargava di colpo (Toki, Oscar, Superfrog...). Ora è a posto dal primo istante.
- WHDLoad: **niente più striscia nera a sinistra in Toki**. Il gioco lascia vuota una parte della sua finestra: ora l'immagine riempie lo schermo senza contarla.
- WHDLoad: **il pannello di Oscar AGA è al suo posto**. Vite, punti e cuori erano spostati a sinistra, tagliati da un lato e con un vuoto dall'altro.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- WHDLoad: **the picture no longer settles after a level starts**. With the "stretch" or "zoom" fit, a few seconds after a change of screen the game moved and grew all at once (Toki, Oscar, Superfrog...). Now it is in place from the first moment.
- WHDLoad: **no more black strip at the left in Toki**. The game leaves a part of its window empty: now the picture fills the screen without it.
- WHDLoad: **the panel of Oscar AGA is in its place**. Lives, score and hearts were too far left, cut on one side and with a gap on the other.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.37

### Italiano

Correzioni:
- WHDLoad: **Toki si vede bene**. Nella parte bassa dello schermo Toki e i mostri avevano pezzi con i colori sbagliati, e sopra il pannello comparivano righe di trattini. Il gioco disegna l'immagine successiva mentre la precedente è ancora sullo schermo: ora il blitter ci mette il suo tempo anche per l'immagine, come su un Amiga. Vale per ogni gioco che disegna così.

Novità sperimentale:
- **NetBSD/amiga completo, con lo schermo e il server X**: `ami68x --netbsd netbsd-WSCONS.gz <disco> -g` apre lo schermo dell'Amiga in una finestra (640×400, 256 colori), con tastiera e mouse; `startx` avvia le finestre. F11 lascia il mouse, F12 mette a schermo intero. I tasti della tastiera vera scrivono il loro carattere, lettere accentate escluse.
- NetBSD: provata l'installazione di tutti i set di NetBSD 11.1, compilatore C e X compresi, su un disco da 2 GB. Istruzioni e limiti nel README. Il sistema già installato è in `ami68x-netbsd.zip`: si scompatta nella cartella di ami68x e si apre `NetBSD.cmd` (disco da 2 GB).
- NetBSD: la macchina va veloce quanto il PC permette, con l'orologio giusto; prima la velocità era fissa.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- WHDLoad: **Toki looks right**. In the lower part of the screen Toki and the monsters had pieces in the wrong colours, and lines of dashes appeared above the panel. The game draws the next picture while the previous one is still on the screen: now the blitter takes its time for the picture too, as on an Amiga. This holds for every game that draws that way.

Experimental:
- **The complete NetBSD/amiga, with its screen and the X server**: `ami68x --netbsd netbsd-WSCONS.gz <disk> -g` opens the Amiga's screen in a window (640×400, 256 colours), with keyboard and mouse; `startx` starts the windows. F11 lets the mouse go, F12 is full screen. The real keyboard's keys type their own character, except accented letters.
- NetBSD: installing all the sets of NetBSD 11.1, C compiler and X included, was tried on a 2 GB disk. Instructions and limits in the README. The system already installed is in `ami68x-netbsd.zip`: unzip it into ami68x's folder and open `NetBSD.cmd` (a 2 GB disk).
- NetBSD: the machine runs as fast as the PC allows, with the right clock; its speed used to be fixed.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.36

### Italiano

Correzioni:
- **Deluxe Paint IV si apre dal suo dischetto**. Il doppio clic sull'ADF si fermava con un errore; ora parte il Workbench del dischetto. Vale per i dischetti dei programmi di quegli anni che si avviano con il `LoadWB` di AmigaOS 1.2 o 1.3.
- Deluxe Paint IV aperto dal Workbench dell'hard disk: **niente più «Non posso aprire il carattere dpaint.font 8»**. Il programma sposta `FONTS:` sul suo dischetto, ma ami68x continuava a cercare i caratteri sull'hard disk. Vale per ogni assegnamento spostato da un disco a un altro.
- Deluxe Paint IV: **le animazioni si creano** anche avviandolo dalla sua icona, senza «Memoria Insufficiente per l'animazione» (prima serviva l'opzione `-a 30`).
- Deluxe Paint IV: **i pulsanti della barra si vedono in ogni formato**. In Med-Res, Interlace e Hi-Res i disegni dei pulsanti restavano neri; solo in Lo-Res erano giusti.
- **Schermi a 64 colori (Extra Halfbrite) e HAM con i loro colori**. In Deluxe Paint IV a 64 colori metà della tavolozza era nera.
- WHDLoad: **Civilization AGA parte**. Si fermava con «TDREASON_MUSTREG»: il suo Slave, del 2009, chiede se WHDLoad è registrato. La registrazione di WHDLoad non esiste più dal 2015. Parte da solo con la CPU veloce (x8): a velocità A500 la creazione del mondo durava circa 4 minuti. I titoli si saltano con Invio.
- `Assign NOME:` senza cartella ora toglie davvero l'assegnamento.
- **Programmi per FPU (68881/68882): calcoli giusti dopo una chiamata**. Salvando i registri in virgola mobile nello stack (`FMOVEM`), ami68x ne salvava altri al posto di quelli richiesti: un programma poteva ritrovarsi numeri sbagliati.

Novità sperimentale:
- **NetBSD/amiga si avvia**: `ami68x --netbsd <kernel> <disco>`, su un Amiga 4000 con 68030 e MMU, con dischi IDE e la console nel terminale. I file di NetBSD vanno scaricati a parte. Si arriva alla riga di comando e al programma di installazione; l'installazione completa non è ancora stata provata. Istruzioni nel README.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- **Deluxe Paint IV opens from its floppy**. A double click on the ADF stopped with an error; now the floppy's Workbench starts. This holds for the program floppies of those years that boot with the `LoadWB` of AmigaOS 1.2 or 1.3.
- Deluxe Paint IV opened from the hard disk's Workbench: **no more "Can't open font dpaint.font 8"**. The program moves `FONTS:` to its floppy, but ami68x went on looking for the fonts on the hard disk. This holds for any assign moved from a disk to another.
- Deluxe Paint IV: **animations can be made** when it is started from its icon too, without "Not enough memory to animate" (it used to need the option `-a 30`).
- Deluxe Paint IV: **the toolbar's buttons show in every format**. In Med-Res, Interlace and Hi-Res the pictures on the buttons stayed black; only in Lo-Res were they right.
- **64-colour (Extra Halfbrite) and HAM screens show their own colours**. In Deluxe Paint IV with 64 colours half of the palette was black.
- WHDLoad: **Civilization AGA starts**. It used to stop with "TDREASON_MUSTREG": its Slave, from 2009, asks whether WHDLoad is registered. WHDLoad's registration ended in 2015. It starts with the fast CPU (x8) by itself: at an A500's speed making the world took about 4 minutes. Return skips the titles.
- `Assign NAME:` with no directory now really removes the assign.
- **FPU programs (68881/68882): right results after a call**. When floating point registers were saved on the stack (`FMOVEM`), ami68x saved others in place of the ones asked for: a program could find wrong numbers in them.

Experimental:
- **NetBSD/amiga starts**: `ami68x --netbsd <kernel> <disk>`, on an Amiga 4000 with a 68030 and its MMU, with IDE disks and the console in the terminal. NetBSD's files are downloaded separately. It gets to the command line and to the installation program; the complete installation has not been tried yet. Instructions in the README.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.35

### Italiano

Correzioni:
- MUI: **niente più Guru cliccando nelle preferenze**. Il clic sull'immagine sotto la lista bloccava ami68x; ora apre la sua finestra, come su un Amiga.
- MUI: **le pagine delle preferenze si aprono tutte** (System, Windows, Groups, Listviews, Navigation, MagicWB...). Prima quasi tutte lasciavano sullo schermo la pagina «Info»; ora la finestra si allarga quanto serve e si ridisegna pulita.
- L'ultima correzione vale per ogni programma che cambia i limiti della sua finestra (`WindowLimits`) o ne disegna lo sfondo da sé (`WA_BackFill`).

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- MUI: **no more Guru when clicking in the preferences**. A click on the image below the list stopped ami68x; now it opens its window, as on an Amiga.
- MUI: **every page of the preferences opens** (System, Windows, Groups, Listviews, Navigation, MagicWB...). Most of them used to leave the "Info" page on the screen; now the window grows as needed and is redrawn cleanly.
- The last fix holds for any program that changes its window's limits (`WindowLimits`) or draws its background itself (`WA_BackFill`).

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.34

### Italiano

Miglioramenti:
- WHDLoad: **i giochi pesano circa la metà sul PC**. Il disegno dell'immagine dell'Amiga lavora ora a blocchi di pixel invece che un pixel alla volta, e quando un gioco legge o scrive i registri dell'Amiga (video, audio, joystick) il PC non deve più gestire un'eccezione ogni volta. Su un portatile con un Core i3 il lavoro dell'emulazione per quadro scende di circa il 60% in The Settlers e Cannon Fodder CD32, di oltre la metà in Superfrog e del 45% in Oscar AGA (filtro ed effetti dello schermo esclusi). Immagini e suoni non cambiano.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Improvements:
- WHDLoad: **games take about half the work on the PC**. The Amiga's picture is now drawn in blocks of pixels instead of one pixel at a time, and when a game reads or writes the Amiga's registers (video, audio, joystick) the PC no longer has to handle an exception each time. On a laptop with a Core i3 the emulation's work per frame drops by about 60% in The Settlers and Cannon Fodder CD32, by more than half in Superfrog and by 45% in Oscar AGA (the screen's filter and effects not included). Pictures and sound do not change.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.33

### Italiano

Novità:
- WHDLoad: **il tasto Menu della tastiera fa da pulsante destro del mouse**, finché resta premuto. Con il touchpad di un portatile non si riesce a tenere premuto il destro e intanto cliccare il sinistro, come chiede The Settlers per chiamare i geologi (destro sulla bandierina, poi sinistro): ora si tiene premuto il tasto Menu (fra Alt Gr e Ctrl di destra) e si clicca. Tenuto premuto mentre si muove il mouse, fa anche scorrere la mappa.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: **the keyboard's Menu key is the right mouse button**, as long as it is held down. With a laptop's touchpad one cannot hold the right button down while clicking the left one, as The Settlers asks to call the geologists (right on the flag, then left): now hold the Menu key (between Alt Gr and the right Ctrl) and click. Held while the mouse moves, it scrolls the map too.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.32

### Italiano

Correzioni:
- Workbench: **la risoluzione scelta in ScreenMode ora cambia davvero la grandezza di finestre e scritte**, anche con «Normale» spuntato accanto a larghezza e altezza (com'è di solito). In quel caso ScreenMode non scrive 1024×768 ma «la dimensione del modo», e ami68x ignorava la scelta; ora la ricava dal modo scelto (per esempio RTG:1024x768: su un desktop di 1920 pixel 1:1, scritte più piccole).

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- Workbench: **the resolution chosen in ScreenMode now really changes the size of windows and text**, also with "Default" ticked next to width and height (as it usually is). Then ScreenMode does not write 1024×768 but "the mode's size", and ami68x ignored the choice; now it takes it from the mode chosen (for example RTG:1024x768: on a 1920 desktop 1:1 pixels, smaller text).

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.31

### Italiano

Correzioni:
- WHDLoad: **il filtro HD non rallenta più il suono in The Settlers** (e negli altri giochi con molte parti ferme). Il filtro rifà ora solo le righe dello schermo che cambiano da un quadro all'altro: in The Settlers usa circa metà del tempo di prima, meno del filtro super, con un'immagine identica.
- WHDLoad: **un clic veloce del mouse non si perde più**. Se il pulsante veniva premuto e rilasciato fra due quadri il gioco non lo vedeva: ora resta premuto almeno un quadro. In The Settlers il pulsante destro (bandierine, edifici) risponde anche ai clic rapidi.
- Workbench: **la risoluzione di ScreenMode cambia davvero la grandezza delle scritte**. Prima 800 e 1024 su un desktop di 1920 davano la stessa grandezza di sempre; ora 1024 o più dà pixel 1:1 (scritte più piccole, più spazio) e 640 pixel 3 volte più grandi. Salvata con le finestre aperte, un messaggio offre «Riavvia ora».
- WHDLoad: **la musica dell'intro di Superfrog non rallenta più**. L'intro aspetta le righe dello schermo leggendo la posizione del raster migliaia di volte a quadro, e ogni lettura costava al PC un'eccezione (su Windows più lenta ancora): sui PC meno veloci il gioco restava indietro e la musica con lui. Ora, in un ciclo che aspetta il raster, il tempo dell'Amiga avanza di un ottavo di riga a ogni lettura: meno giri per la stessa attesa. Il lavoro per quadro nell'intro è sceso di circa il 40%.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- WHDLoad: **the HD filter no longer slows the sound down in The Settlers** (and other games with much of the screen still). The filter now redoes only the screen's rows that change from one frame to the next: in The Settlers it takes about half the time it did, less than the super filter, with the same picture.
- WHDLoad: **a quick mouse click is no longer lost**. A button pressed and released between two frames went unseen by the game: now it stays down for at least a frame. In The Settlers the right button (flags, buildings) answers quick clicks too.
- Workbench: **ScreenMode's resolution really changes the size of the text**. Before, 800 and 1024 on a 1920 desktop gave the usual size; now 1024 or more gives 1:1 pixels (smaller text, more room) and 640 pixels 3 times bigger. Saved with windows open, a message offers "Restart now".
- WHDLoad: **Superfrog's intro music no longer slows down**. The intro waits for screen lines by reading the beam position thousands of times a frame, and each read cost the PC an exception (slower still on Windows): on slower PCs the game fell behind, its music with it. Now, in a loop waiting for the beam, the Amiga's time moves on an eighth of a line at each read: fewer turns for the same wait. The work per frame in the intro is down by about 40%.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.30

### Italiano

Correzioni:
- WHDLoad: **in Superfrog si vede di nuovo la rana**. Il gioco riusa gli sprite più in basso nello schermo riscrivendone con il copper puntatore e posizione a metà quadro; ami68x considerava finito lo sprite già spento in cima e lo ignorava fino al quadro dopo. Ora una nuova posizione riaccende lo sprite, come sull'Amiga. Vale per tutti i giochi che fanno lo stesso.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- WHDLoad: **Superfrog's frog is visible again**. The game reuses sprites lower down the screen, the copper rewriting their pointer and position mid-frame; ami68x took a sprite switched off at the top as done and ignored it until the next frame. Now a new position re-arms the sprite, as on the Amiga. This holds for every game that does the same.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.29

### Italiano

Correzioni:
- WHDLoad: **il filtro HD non rallenta più il suono**. Il filtro girava sullo stesso core dell'emulazione, e sui PC più lenti il gioco, e il suono con lui, restava indietro. Ora il lavoro è diviso fra i core del PC (tutti meno uno, lasciato all'emulazione): l'immagine è identica, ma il tempo che toglie al gioco è quasi quello del filtro super.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- WHDLoad: **the HD filter no longer slows the sound down**. The filter ran on the emulation's own core, and on slower PCs the game, its sound with it, fell behind. Now the work is shared among the PC's cores (all but one, left to the emulation): the picture is the same, but the time it takes from the game is about that of the super filter.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.28

### Italiano

Novità:
- Workbench: **la risoluzione scelta in Preferenze ▸ ScreenMode ora conta**: decide quanto sono grandi i pixel dell'Amiga sul monitor, come cambiare risoluzione su un Amiga vero (su un monitor 1920: 640 tutto 3 volte più grande, 800 o 1024 2 volte, 1280 o più 1:1). Si applica all'avvio del Workbench; salvata con le finestre aperte vale dal prossimo avvio.
- Impostazioni: **scegliendo le icone GlowIcons, se mancano, ami68x propone di scaricarle da Aminet** e le mette accanto a sé. Non sono nello zip perché la raccolta è di molti autori e non ne permette la ridistribuzione.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- Workbench: **the resolution chosen in Prefs ▸ ScreenMode now counts**: it decides how big the Amiga's pixels are on the monitor, as changing the resolution does on a real Amiga (on a 1920 monitor: 640 everything 3 times bigger, 800 or 1024 twice, 1280 or more 1:1). It applies when the Workbench starts; saved with windows open, from the next start.
- Settings: **choosing the GlowIcons icons, if they are missing, ami68x offers to download them from Aminet** and puts them beside itself. They are not in the zip because the collection is by many authors and does not allow passing it on.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.27

### Italiano

Novità:
- WHDLoad: **nuovo filtro HD**: l'immagine del gioco 4 volte più grande con i contorni ricostruiti. Scalini e diagonali diventano linee lisce, le curve tonde, alla risoluzione piena dello schermo, senza sfocare; a schermo intero si vede molto più pulito. Pulsante **Filtro** nella barra, finestra Impostazioni o `Filter=HD`.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: **new HD filter**: the game's picture 4 times bigger with its edges rebuilt. Stairs and diagonals become smooth lines, curves round, at the screen's full resolution, without blurring; in full screen it looks much cleaner. **Filter** button in the bar, the settings window or `Filter=HD`.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.26

### Italiano

Novità:
- WHDLoad: **Zool AGA parte da solo con la CPU 4 volte più veloce** (Turbo), senza toccare il pulsante CPU. ami68x ha ora un elenco di giochi provati che vogliono un'altra velocità; gli altri, anche quelli AGA come Oscar, partono come un A500, perché molti giochi vanno troppo veloci con una CPU più veloce. Il pulsante CPU, il tooltype `Turbo`/`NoTurbo` e la scelta salvata del gioco valgono più dell'elenco.

Correzioni:
- WHDLoad: **Superfrog (CD32, AGA, ECS) si vede giusto**: prima il terreno era pieno di puntini colorati, mancavano erba e fiori e in fondo allo schermo compariva il cielo. Il copper ora ha i tempi del chip vero: con 5 o più bitplane i piani gli tolgono dei cicli di memoria, e alcuni giochi contano su questo per le loro attese.
- WHDLoad: **in Super Street Fighter II Turbo il fuoco del joystick conferma il personaggio**. Nella scelta il gioco legge i comandi solo come un joypad CD32: ora il joystick emulato (e i tasti JoyKeys) risponde anche così, con il fuoco come tasto rosso e il secondo tasto come blu. Gli altri giochi non vedono differenze.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: **Zool AGA starts by itself with the CPU 4 times as fast** (Turbo), without touching the CPU button. ami68x now has a list of tried games that want another speed; the others, AGA ones like Oscar too, start as an A500, because many games run too fast with a faster CPU. The CPU button, the `Turbo`/`NoTurbo` tool type and the game's saved choice count over the list.

Fixes:
- WHDLoad: **Superfrog (CD32, AGA, ECS) looks right**: before, the ground was full of coloured dots, grass and flowers were missing and the sky showed at the bottom of the screen. The copper now has the real chip's timing: with 5 or more bitplanes the planes take memory cycles from it, and some games count on that for their waits.
- WHDLoad: **in Super Street Fighter II Turbo the joystick's fire confirms the fighter**. At the choice the game reads the controls only as a CD32 pad: now the emulated joystick (and the JoyKeys keys) answers that way too, fire as the red button and the second button as blue. Other games see no difference.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.25

### Italiano

Correzioni:
- Windows: **ami68x.exe non apre più nessuna finestra nera di console**, né con il doppio clic, né aprendo un HDF, un ADF o un gioco, né dai giochi del Workbench: ora è un programma Windows. ami68xw.exe della v0.2.24 non serve più (le associazioni tornano da sole ad ami68x.exe). Dal Prompt dei comandi e da PowerShell scrivi `ami68x` (in PowerShell `.\ami68x`) senza `.exe`: parte il nuovo ami68x.com, che fa aspettare il Prompt e mostra lì cosa scrive.
- Un gioco aperto da Esplora file parte anche se la cartella Work: delle impostazioni non c'è più.
- WHDLoad: **gli effetti sonori dei giochi ora si sentono** (in Flashback c'era la musica dell'intro ma la partita era muta). Molti giochi avviano un effetto e scrivono subito dopo il blocco da ripetere, una parola muta: ami68x prendeva già quella e suonava il silenzio. Ora, come la Paula vera, prende il campione nell'istante in cui il canale parte.
- Audio: se Windows non apre la scheda con WASAPI, ami68x prova DirectSound e winmm; nel log (`whdload.log`, `ami68x.log`) una riga dice quale scheda suona, o perché nessuna.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- Windows: **ami68x.exe no longer opens any black console window**, not with the double click, not when opening an HDF, an ADF or a game, not from the Workbench's games: it is now a Windows program. v0.2.24's ami68xw.exe is no longer needed (the associations go back to ami68x.exe by themselves). From the Command Prompt and PowerShell type `ami68x` (in PowerShell `.\ami68x`) with no `.exe`: that runs the new ami68x.com, which makes the prompt wait and shows what it writes there.
- A game opened from File Explorer starts even when the settings' Work: folder is gone.
- WHDLoad: **games' sound effects are now heard** (Flashback had its intro music but a silent game). Many games start an effect and at once write the block to repeat, a silent word: ami68x already took that one and played silence. Now, as the real Paula does, it takes the sample the moment the channel starts.
- Audio: when Windows cannot open the card with WASAPI, ami68x tries DirectSound and winmm; a line in the log (`whdload.log`, `ami68x.log`) says which card plays, or why none does.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.24

### Italiano

Novità e correzioni:
- Windows: nuovo **ami68xw.exe**, da usare per il doppio clic. Avvia ami68x senza la finestra nera della console, che prima si vedeva per un attimo aprendo un HDF, un ADF o un gioco. Le associazioni dei file, "Apri con ami68x" e "Invia a" ora usano ami68xw.exe (quelle già fatte passano a lui da sole). ami68x.exe resta per il Prompt dei comandi e PowerShell.
- Giochi WHDLoad: se un gioco si ferma con un errore, il log `.ami68x\whdload.log` contiene ora anche gli ultimi blocchi eseguiti, il codice, lo stack, la memoria e il Kickstart usato, per capire dove è andato storto.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New and fixed:
- Windows: new **ami68xw.exe**, for the double click. It starts ami68x without the black console window, which before showed for a moment when opening an HDF, an ADF or a game. The file associations, "Open with ami68x" and "Send To" now use ami68xw.exe (those already made move to it by themselves). ami68x.exe stays for the Command Prompt and PowerShell.
- WHDLoad games: when a game stops with an error, the log `.ami68x\whdload.log` now also holds the last blocks run, the code, the stack, the memory and the Kickstart used, to see where it went wrong.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.23

### Italiano

Correzioni:
- Windows: un gioco aperto dal Workbench non apre più una finestra di console dietro di sé (sembrava aperto due volte, e chiudere quella finestra chiudeva il gioco). I suoi messaggi vanno in `.ami68x\whdload.log` (nella cartella dell'utente) e, se il gioco si ferma con un errore, una finestra ne mostra il motivo.
- Un disco `.adf` o `.hdf` rovinato, incompleto o senza Workbench: la finestra delle impostazioni lo dice con un messaggio appena lo scegli o lo trascini, non solo quando premi **Avvia il Workbench**.
- Tenendo premuto Maiusc all'avvio, la finestra delle impostazioni viene davanti alle altre invece di restare ridotta a icona.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- Windows: a game opened from the Workbench no longer opens a console window behind it (it looked opened twice, and closing that window closed the game). Its messages go into `.ami68x\whdload.log` (in the user's folder) and, when the game stops with an error, a window shows why.
- A damaged, incomplete or Workbench-less `.adf` or `.hdf` disk: the settings window says so with a message as soon as you choose or drop it, not only when you press **Start the Workbench**.
- Holding Shift at start, the settings window comes in front of the others instead of staying minimized.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.22

### Italiano

Correzioni:
- **Avvia il Workbench** con un disco che non ha il Workbench: la finestra delle impostazioni ora lo dice (manca `C/LoadWB`, o non è un disco AmigaDOS) invece di non fare niente.
- Partito con un doppio clic, senza console, ami68x scrive i suoi messaggi in `.ami68x\ami68x.log` (nella cartella dell'utente): se il Workbench o un gioco si fermano con un errore, una finestra ne mostra le ultime righe. Prima l'errore si perdeva e sembrava che non succedesse niente.
- Giochi WHDLoad: i pulsanti **Filtro** e **Formato** della barra ora cambiano solo il gioco in corso e non scrivono più la scelta per tutti i giochi. La scelta di base (filtro *super* e formato *pieno*, se non la cambi) sta solo nella finestra delle impostazioni e vale per tutti i giochi, avviati da lì, dal Workbench o dalla riga di comando. Prima un clic di prova sulla barra cambiava tutti i giochi dopo. Se nelle impostazioni vedi un altro formato, rimetti *pieno* e premi **Salva**.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

Fixes:
- **Start the Workbench** with a disk that has no Workbench: the settings window now says so (no `C/LoadWB`, or not an AmigaDOS disk) instead of doing nothing.
- Started with a double click, with no console, ami68x writes its messages into `.ami68x\ami68x.log` (in the user's folder): when the Workbench or a game stops with an error, a window shows the last lines. Before, the error was lost and it looked as if nothing happened.
- WHDLoad games: the toolbar's **Filter** and **Fit** buttons now change only the game being played and no longer write the choice for every game. The default (the *super* filter and the *stretch* fit, unless you change it) is only in the settings window, and holds for every game, started from there, from the Workbench or from the command line. Before, one click on the bar to try changed every game after. If the settings show another fit, set *stretch* again and press **Save**.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.21

### Italiano

Novità:
- Doppio clic sugli archivi **.lha** dei giochi WHDLoad, come si scaricano da Internet: ami68x li estrae una volta sola in `.ami68x\WHDLoad\<nome>` (nella cartella dell'utente) e il gioco parte, dalla sua icona (così valgono i suoi tooltype) o dal suo Slave. Le volte dopo parte subito; l'archivio viene estratto di nuovo solo se cambia, e i salvataggi del gioco restano. Un archivio senza gioco: ami68x chiede se estrarlo in una cartella accanto e poi la apre. **Associa ad ami68x** ora comprende anche .lha e .lzh, ma prende il doppio clic solo se nessun altro programma li apre già (con WinRAR o 7-Zip resta a loro, e ami68x è in **Apri con**). Gli archivi si possono anche trascinare sull'icona o sulla finestra delle impostazioni, o scegliere con **Avvia un gioco...**

Correzioni:
- **The Settlers**: i colori sbagliati (la pietra in bianco e nero, il cielo scuro, il prato). Il gioco cambia i puntatori dei bitplane e il numero di piani con il copper alla fine di una riga, dopo il fetch dei dati: ora valgono dalla riga dopo, come sul chip.
- Paula: un periodo 0 è il più lungo (65536), come sul chip, e non il più corto.

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- Double click on the **.lha** archives of WHDLoad games, as downloaded from the Internet: ami68x unpacks them once into `.ami68x\WHDLoad\<name>` (in the user's folder) and the game starts, from its icon (so that its tool types count) or from its Slave. The next times it starts at once; the archive is unpacked again only when it changes, and the game's saves stay. An archive with no game: ami68x asks whether to unpack it into a folder beside it, then opens it. **Open them with ami68x** now covers .lha and .lzh too, but takes the double click only when no other program opens them already (with WinRAR or 7-Zip it stays theirs, and ami68x is in **Open with**). The archives can also be dropped onto the icon or onto the settings window, or chosen with **Start a game...**

Fixes:
- **The Settlers**: the wrong colours (the stone in black and white, the dark sky, the grass). The game changes the bitplane pointers and the number of planes with the copper at the end of a line, after the data fetch: they now count from the next line, as on the chip.
- Paula: a period of 0 is the longest (65536), as on the chip, not the shortest.

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.20

### Italiano

Novità:
- Doppio clic sui file Amiga. Nelle impostazioni di ami68x, su Windows, **Associa ad ami68x** fa aprire ad ami68x i file **.adf**, **.hdf** e **.slave** con un doppio clic (con il loro nome e l'icona di ami68x), aggiunge **Apri con ami68x** al menu del tasto destro e ami68x a **Invia a**, per i programmi Amiga senza estensione. Non serve l'amministratore; **Togli l'associazione** toglie tutto. Gli stessi file si possono trascinare sull'icona di ami68x.exe. Uno Slave (o l'icona di un gioco WHDLoad) fa partire il gioco; un disco con il Workbench parte come Workbench; un altro disco entra nel Workbench scelto nelle impostazioni, in DF1: o DH1:; un dischetto non AmigaDOS (un gioco che parte da solo dal boot) viene rifiutato con un messaggio che spiega perché; un programma Amiga parte come dal CLI e la finestra nera resta aperta finché non premi un tasto

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- Double click on Amiga files. In the ami68x settings, on Windows, **Open them with ami68x** makes a double click open **.adf**, **.hdf** and **.slave** files with ami68x (with their name and ami68x's icon), adds **Open with ami68x** to the right-click menu and ami68x to **Send to**, for the Amiga programs without an extension. No administrator is needed; **Remove the association** takes it all away. The same files can be dropped onto the icon of ami68x.exe. A Slave (or the icon of a WHDLoad game) starts the game; a disk with the Workbench starts as the Workbench; another disk goes into the Workbench chosen in the settings, in DF1: or DH1:; a floppy that is not AmigaDOS (a game that boots by itself) is refused with a message that says why; an Amiga program starts as from the CLI and the black window stays open until a key is pressed

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.19

### Italiano

Novità:
- La finestra **Impostazioni di ami68x**: un doppio clic su ami68x (senza argomenti) la apre. Si sceglie il disco del Workbench (un HDF con AmigaOS installato o il dischetto Workbench 3.1 come ADF), la cartella Work:, la cartella delle ROM Kickstart, le icone del Workbench (del disco, NewIcons o GlowIcons) e come si vedono i giochi WHDLoad (filtro, formato, schermo intero). **Scegli...** apre la finestra di scelta di Windows (il Finder su macOS); file e cartelle si possono anche trascinare. **Avvia il Workbench** salva e parte; **Avvia un gioco...** fa partire un gioco WHDLoad. Dal doppio clic seguente il Workbench parte subito, senza riga di comando; tenendo premuto **Maiusc** all'avvio (o con `--impostazioni`) torna la finestra. Le scelte stanno in `ami68x.prefs`, accanto a `whdload.prefs`, che ora ricorda anche lo schermo intero dei giochi (`FullScreen=Yes`)
- WHDLoad: il filtro **super**, ora il predefinito: una via di mezzo fra morbido, liscio e nitido. Il dithering (le scacchiere e le righe alterne di puntini) si fonde nei colori che voleva dare, come su un televisore; gli scalini dei pixel si ammorbidiscono a metà, senza diventare le bolle tonde di *liscio*; poi l'immagine si ingrandisce come con *nitido*, con i bordi netti. Il testo sottile resta nitido. Costa circa 1,3 ms a fotogramma: il gioco non rallenta. Il pulsante **Filtro** passa da super a CRT, nitido, liscio e morbido; `Filter=Super` dai tooltype

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- The **ami68x settings** window: a double click on ami68x (no arguments) opens it. You choose the Workbench disk (an HDF with AmigaOS installed or the Workbench 3.1 floppy as an ADF), the Work: folder, the Kickstart ROMs folder, the Workbench icons (the disk's own, NewIcons or GlowIcons) and how the WHDLoad games look (filter, format, full screen). **Choose...** opens the Windows file dialog (the Finder on macOS); files and folders can also be dropped onto it. **Start the Workbench** saves and starts; **Start a game...** starts a WHDLoad game. From the next double click on the Workbench starts at once, without a command line; holding **Shift** at the start (or `--settings`) brings the window back. The choices are in `ami68x.prefs`, next to `whdload.prefs`, which now also remembers the games' full screen (`FullScreen=Yes`)
- WHDLoad: the **super** filter, now the default: halfway between soft, smooth and sharp. The dithering (checkerboards and alternate lines of dots) melts into the colours it stood for, as on a television; the pixels' stairs are softened by half, without becoming the round blobs of *smooth*; then the picture is made bigger as with *sharp*, with clean edges. Thin text stays sharp. It costs about 1.3 ms a frame: the game does not slow down. The **Filter** button goes from super to CRT, sharp, smooth and soft; `Filter=Super` from the tool types

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.18

### Italiano

Novità:
- WHDLoad: l'immagine sullo schermo grande. Il pulsante **Formato** toglie il bordo nero: *pieno*, ora il predefinito, mette l'immagine del gioco su tutto lo schermo, senza bande; *zoom* la mostra alta quanto lo schermo e con le sue proporzioni; *originale* è il quadro di prima, con il bordo. Il pulsante **Filtro**: *CRT*, ora il predefinito (le righe e la morbidezza di un televisore: il dithering si fonde nei colori, come su un Amiga attaccato alla TV), *nitido* (pixel quadrati e netti), *liscio* (i bordi dei pixel arrotondati con Scale2x) e *morbido* (sfumato, come prima). Il gioco non rallenta: CRT costa circa 1 ms a fotogramma e liscio 2,4 ms, nitido e morbido li fa la scheda video. Le due scelte valgono per tutti i giochi (`~/.ami68x/whdload.prefs`, su Windows `%USERPROFILE%\.ami68x`); le opzioni `Filter=` e `Fit=` fanno lo stesso dai tooltype. La barra va su due righe se la finestra è stretta

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: the picture on a big screen. The **Fit** button takes away the black border: *stretch*, now the default, puts the game's picture over the whole screen, without bars; *zoom* shows it as high as the screen and with its proportions; *frame* is the picture as before, with the border. The **Filter** button: *CRT*, now the default (a television's lines and softness: the dithering melts into the colours, as on an Amiga plugged into a TV), *sharp* (square, clean pixels), *smooth* (the pixels' stairs rounded with Scale2x) and *soft* (blurred, as before). The game does not slow down: CRT costs about 1 ms a frame and smooth 2.4 ms, the graphics card does sharp and soft. Both choices hold for every game (`~/.ami68x/whdload.prefs`, on Windows `%USERPROFILE%\.ami68x`); the options `Filter=` and `Fit=` do the same from the tool types. The bar goes on two rows when the window is narrow

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.17

### Italiano

Novità:
- WHDLoad: l'opzione `SteadyColors` e il pulsante **Colori: fermi**. In The Secret of Monkey Island, come su un Amiga, i pixel di un colore della stanza (contorni di corde, tetti, lampioni, visi) lampeggiano insieme al puntatore, perché il gioco scrive il colore del cursore nello stesso registro (`COLOR17`). Con l'opzione lo sfondo tiene il colore della stanza e lampeggia solo il puntatore. Il pulsante compare solo per i giochi che lo fanno; la scelta si ricorda nel file `.ami68x` del gioco

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: the option `SteadyColors` and the button **Colours: steady**. In The Secret of Monkey Island, as on an Amiga, the pixels of one of the room's colours (outlines of ropes, roofs, lamps, faces) pulse with the pointer, because the game writes the cursor's colour in the same register (`COLOR17`). With the option the picture keeps the room's colour and only the pointer pulses. The button appears only for games that do it; the choice is remembered in the game's `.ami68x` file

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.16

### Italiano

Novità:
- WHDLoad: un pulsante **CPU** sulla barra della finestra, e l'opzione `Turbo` (`Turbo=2`...`8`): il 68000 quattro volte più veloce, come con una scheda acceleratrice, mentre i chip restano al loro tempo. I giochi che su un A500 vanno a scatti diventano fluidi: The Secret of Monkey Island passa da circa 6 a 15 immagini al secondo quando Guybrush cammina o lo schermo scorre. Con **CPU: Auto** (`Turbo=Auto`) la CPU accelera solo quando il gioco è in ritardo e torna quella di un A500 quando il gioco è tranquillo; la scelta del pulsante si ricorda per ogni gioco (un file `.ami68x` accanto allo Slave); `NoTurbo` torna all'A500

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: a **CPU** button on the window's bar, and the option `Turbo` (`Turbo=2`...`8`): the 68000 four times as fast, as with an accelerator board, while the chips keep their time. Games that are jerky on an A500 become smooth: The Secret of Monkey Island goes from about 6 to 15 pictures a second when Guybrush walks or the screen scrolls. With **CPU: Auto** (`Turbo=Auto`) the CPU speeds up only when the game is late and goes back to an A500's when the game is calm; the button's choice is remembered for each game (a `.ami68x` file next to the Slave); `NoTurbo` goes back to the A500

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.15

### Italiano

Novità:
- Documentazione: il README ha una sezione sui giochi e le demo WHDLoad, con gli screenshot (Oscar AGA con la barra, The Addams Family, North & South, Another World, i giochi del Workbench), i tasti, le opzioni e dove mettere il Kickstart; i LEGGIMI/README negli zip spiegano come lanciarli

Correzioni:
- WHDLoad: Cannon Fodder CD32 parte e si gioca. Si fermava subito con `TDREASON_PATCHALIGN` ("PLCMD_L a un indirizzo dispari"): il controllo dell'allineamento delle patch list vale ora, come in WHDLoad, solo per gli Slave fatti per WHDLoad 17 o successivi. Poi un `PL_S` che salta 2 byte scrive un `NOP`, come fa WHDLoad, e non un `BRA.W` che finiva su un'istruzione illegale
- WHDLoad: The Secret of Monkey Island (Slave v3.5 di JOTD) disegna gli sfondi delle stanze; prima si vedevano solo i personaggi su fondo nero, con delle strisce. Lo Slave legge i dati delle stanze solo da indirizzi con il byte alto 0 o quello della ExpMem, e la ExpMem dei giochi che vogliono il Kickstart stava a $FC0000 con la memoria fast oltre i 16 MB. Ora è a $200000, sotto i 16 MB come su un A500 espanso, con una copia del Kickstart all'indirizzo della ROM tenuta allineata

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- Documentation: the README has a section on WHDLoad games and demos, with screenshots (Oscar AGA with the bar, The Addams Family, North & South, Another World, the Workbench games), the keys, the options and where to put the Kickstart; the LEGGIMI/README files in the zips explain how to start them

Fixes:
- WHDLoad: Cannon Fodder CD32 starts and plays. It stopped at once with `TDREASON_PATCHALIGN` ("PLCMD_L at an odd address"): patch lists' alignment is now checked, as in WHDLoad, only for Slaves made for WHDLoad 17 or later. Then a `PL_S` skipping 2 bytes writes a `NOP`, as WHDLoad does, not a `BRA.W` that ended on an illegal instruction
- WHDLoad: The Secret of Monkey Island (JOTD's Slave v3.5) draws the rooms' backgrounds; before only the characters showed, on black with stripes. The Slave reads the room data only from addresses whose top byte is 0 or ExpMem's, and the ExpMem of games that want the Kickstart was at $FC0000 with fast memory past 16 MB. Now it is at $200000, below 16 MB as on an expanded A500, with a copy of the Kickstart at the ROM's address kept in step

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.14

### Italiano

Novità:
- WHDLoad: una barra in cima alla finestra del gioco con **Salva stato**, **Carica stato** e **Schermo intero (F12)**. Lo stato (memoria, CPU, chip, CIA, copper, audio) va in un file accanto allo Slave (`OscarAGA.state`) e resta fra una partita e l'altra; un gioco lanciato da un'immagine disco lo riporta sull'immagine alla fine. Se il gioco ha preso il mouse, `F11` lo libera per arrivare ai pulsanti
- Giochi del Workbench (MiniArcanoid, WBArmy, WBsteroids da Aminet): ami68x ora serve i CIA (tasto del mouse e fuoco a `$BFE001`, timer, TOD), `JOY0DAT`/`JOY1DAT`/`POTGOR` e una lowlevel.library nativa (`ReadJoyPort`, `GetKey`, `QueryKeys`, `ElapsedTime`); il joystick è il gamepad, o le frecce con Ctrl. Prima si fermavano con "access to unmapped address $00bfe001" e "lowlevel.library: initialisation failed". WBArmy vuole il suo font installato con il suo `InstallFont`

Correzioni:
- Un programma che mette i suoi vettori di eccezione nella tabella a `$0` (le `TRAP` di WBArmy) li vede usati, invece di finire nel `tc_TrapCode` del task

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad: a bar at the top of the game's window with **Save state**, **Load state** and **Full screen (F12)**. The state (memory, CPU, chips, CIAs, copper, audio) goes to a file next to the Slave (`OscarAGA.state`) and stays from one game to the next; a game started from a disk image takes it back onto the image at the end. If the game has taken the mouse, `F11` frees it to reach the buttons
- Workbench games (MiniArcanoid, WBArmy, WBsteroids from Aminet): ami68x now serves the CIAs (mouse button and fire at `$BFE001`, timers, TOD), `JOY0DAT`/`JOY1DAT`/`POTGOR` and a native lowlevel.library (`ReadJoyPort`, `GetKey`, `QueryKeys`, `ElapsedTime`); the joystick is the gamepad, or the arrow keys with Ctrl. Before, they stopped with "access to unmapped address $00bfe001" and "lowlevel.library: initialisation failed". WBArmy wants its font installed with its own `InstallFont`

Fixes:
- A program that puts its own exception vectors in the table at `$0` (WBArmy's `TRAP`s) gets them used, instead of ending in the task's `tc_TrapCode`

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.13

### Italiano

Novità:
- WHDLoad su Windows: i tasti cursore, Ctrl (fuoco) e Alt destro (secondo pulsante) fanno da joystick senza bisogno dell'opzione `JoyKeys`; `NoJoyKeys` (opzione o tooltype) li rende di nuovo tasti
- WHDLoad: un clic nella finestra del gioco prende il mouse e nasconde il puntatore di Windows, così resta solo quello del gioco (in North & South i due non coincidevano); `F11` libera il mouse

Correzioni:
- WHDLoad: l'icona di un gioco trova lo Slave anche se il tooltype `Slave=` lo scrive con altre maiuscole del file (`North&South.slave` per `North&South.Slave`), come AmigaDOS; prima su Linux il gioco non partiva
- WHDLoad: i tooltype che non sono per WHDLoad, come le immagini delle icone NewIcons (`IM1=`, `IM2=`), non vengono più stampati come opzioni ignorate
- Workbench: dopo aver avviato un gioco con il doppio clic, il clic smetteva di aprire icone e cassetti e portava solo la finestra in primo piano. La finestra del gioco si prendeva il rilascio del tasto e ami68x mandava i clic seguenti alla finestra dell'icona; ora quel rilascio perso arriva alla sua finestra appena il puntatore si muove senza tasti o al clic dopo
- WHDLoad, AGA: lo scorrimento di `BPLCON1` non va oltre un blocco di prelievo di `FMODE`, come sul chip; in Oscar AGA una fascia a sinistra mostrava lo sfondo al posto del livello

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

New:
- WHDLoad on Windows: the cursor keys, Ctrl (fire) and right Alt (second button) work as the joystick without the `JoyKeys` option; `NoJoyKeys` (option or tool type) makes them keys again
- WHDLoad: a click in the game's window takes the mouse and hides the Windows pointer, so only the game's is left (in North & South the two did not match); `F11` frees the mouse

Fixes:
- WHDLoad: a game's icon finds the Slave even when the `Slave=` tool type writes it in other capitals than the file (`North&South.slave` for `North&South.Slave`), as AmigaDOS does; before, on Linux, the game did not start
- WHDLoad: tool types that are not for WHDLoad, as the images of NewIcons icons (`IM1=`, `IM2=`), are no longer printed as ignored options
- Workbench: after starting a game with a double click, clicks stopped opening icons and drawers and only brought the window to the front. The game's window took the button's release and ami68x sent the following clicks to the icon's window; now that lost release reaches its window as soon as the pointer moves with no button or at the next click
- WHDLoad, AGA: `BPLCON1`'s scroll goes no further than an `FMODE` fetch block, as on the chip; in Oscar AGA a strip on the left showed the background instead of the level

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.12

### Italiano

Novità:
- **WHDLoad**: i giochi e le demo installati con WHDLoad partono, con `ami68x --whdload Gioco.slave`, con un doppio clic sull'icona dal Workbench o con `ami68x --whdload Gioco.info`. Il codice di WHDLoad non serve e non c'è: le funzioni resload, la CPU, i chip custom e i CIA sono di ami68x. Tutte le 324 prove della suite QA di WHDLoad passano. Dettagli in WHDLOAD.md
  - Chip: copper, bitplane, sprite, blitter con i suoi tempi, audio della Paula (con `ADKCON` e il filtro del LED), joystick, gamepad, mouse e joypad CD32, sui cicli di un 68000 vero
  - AGA (A1200): 8 piani, 256 colori a 24 bit, HAM8, sprite larghi, scan doubling, sprite nel bordo; dal flag dello Slave, dal nome ("AGA") o con l'opzione `AGA` (`ECS` per toglierla)
  - NTSC (opzione `NTSC`), modi a 31 kHz
  - Decompressori RNC, Imploder, TPWM, Crunch-Mania; `resload_Delta`; `resload_Protect*`
  - Dati come archivio LhA/Zip (`Data=gioco.lha`) o su un'immagine ADF/HDF; il bit `d` dei file, la cache di scrittura
  - kickemu: gli Slave che vogliono il Kickstart usano la ROM dell'utente (da `~/.ami68x/Kickstarts`, `AMI68X_KICKSTARTS` o `DEVS:Kickstarts`); ami68x non la contiene
  - Audio senza buchi e con 40-50 ms di latenza; `AMI68X_WHDSTATS=1` stampa velocità, ritardi e audio all'uscita
  - **Scorrimento fluido**: su un monitor a 50 o 100 Hz l'emulazione segue la sincronia verticale; su un monitor a 60 Hz `F12` o `Alt+Invio` passano allo schermo intero a 50 Hz, e in finestra c'è l'opzione `Blend`
  - Provati: The Addams Family, Oscar AGA, North & South e Another World (Kickstart 1.3), demo di Aminet
- Chip custom anche fuori da WHDLoad: registri a `$DFF000` e blitter; Deluxe Paint IV disegna, salva, stampa e fa le animazioni
- Requester di Intuition, `dl_Root` di dos.library
- ABasiC (1985) parte
- Build macOS su un runner Intel di GitHub

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

What is new:
- **WHDLoad**: games and demos installed with WHDLoad start, with `ami68x --whdload Game.slave`, with a double click on their icon from the Workbench or with `ami68x --whdload Game.info`. WHDLoad's code is not needed and not included: the resload functions, the CPU, the custom chips and the CIAs are ami68x's own. All 324 tests of the WHDLoad QA suite pass. Details in WHDLOAD.en.md
  - Chips: copper, bitplanes, sprites, the blitter with its timing, Paula audio (with `ADKCON` and the LED filter), joystick, gamepad, mouse and CD32 joypad, on the cycles of a real 68000
  - AGA (A1200): 8 planes, 256 colors in 24 bits, HAM8, wide sprites, scan doubling, border sprites; from the Slave's flag, its name ("AGA") or the `AGA` option (`ECS` turns it off)
  - NTSC (`NTSC` option), 31 kHz modes
  - RNC, Imploder, TPWM, Crunch-Mania decrunchers; `resload_Delta`; `resload_Protect*`
  - Data as a LhA/Zip archive (`Data=game.lha`) or on an ADF/HDF image; the files' `d` bit, the write cache
  - kickemu: Slaves that want the Kickstart use the user's ROM (from `~/.ami68x/Kickstarts`, `AMI68X_KICKSTARTS` or `DEVS:Kickstarts`); ami68x does not contain one
  - Audio without gaps and with 40-50 ms of latency; `AMI68X_WHDSTATS=1` prints speed, delays and audio on quitting
  - **Smooth scrolling**: on a 50 or 100 Hz display the emulation follows the vertical sync; on a 60 Hz display `F12` or `Alt+Return` go to 50 Hz full screen, and in a window there is the `Blend` option
  - Tried: The Addams Family, Oscar AGA, North & South and Another World (Kickstart 1.3), demos from Aminet
- Custom chips outside WHDLoad too: registers at `$DFF000` and the blitter; Deluxe Paint IV draws, saves, prints and makes animations
- Intuition requesters, dos.library's `dl_Root`
- ABasiC (1985) starts
- macOS build on an Intel GitHub runner

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.11

### Italiano

Novità:
- Nuovo titolo: "ami68x — Run Amiga Native on Windows and macOS X on Intel"
- Documentazione anche in inglese: README.en.md, README.txt negli zip per Windows e macOS, libs/README.txt
- Note di rilascio in italiano e in inglese (RELEASES.md)
- La domanda all'uscita dal Workbench è in italiano o in inglese secondo la lingua del sistema (AMI68X_LANG=it o en per sceglierla)

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

What is new:
- New title: "ami68x — Run Amiga Native on Windows and macOS X on Intel"
- Documentation in English too: README.en.md, README.txt in the Windows and macOS zips, libs/README.txt
- Release notes in Italian and English (RELEASES.md)
- The question shown when quitting the Workbench is in Italian or English depending on the system language (AMI68X_LANG=it or en chooses it)

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.10

### Italiano

Novità:
- Il Workbench usa la profondità scelta in ScreenMode, fino a 256 colori; l'HDF parte già a 256 colori
- ObtainBestPen, ObtainPen e ReleasePen gestiscono le penne libere come graphics.library: Directory Opus e i programmi con MagicWB hanno i colori giusti
- Se la memoria chip finisce, le bitmap vengono allocate in un'altra memoria

### English

What is new:
- The Workbench uses the depth chosen in ScreenMode, up to 256 colors; the HDF already starts at 256 colors
- ObtainBestPen, ObtainPen and ReleasePen manage free pens as graphics.library does: Directory Opus and MagicWB programs get the right colors
- When chip memory runs out, bitmaps are allocated in other memory

## v0.2.9

### Italiano

Novità:
- Sfondo di ami68x nell'HDF e negli zip; un'immagine grande riempie la finestra del Workbench, scalata
- ShowConfig, MEmacs, Ed, KeyShow e MUI dall'HDF; palette MagicWB; uscita dal Workbench

### English

What is new:
- ami68x backdrop in the HDF and in the zips; a large image fills the Workbench window, scaled
- ShowConfig, MEmacs, Ed, KeyShow and MUI from the HDF; MagicWB palette; quitting the Workbench

## v0.2.8

### Italiano

Novità:
- tools/crea-hdf-wb31.py: un HDF con AmigaOS 3.1 dai propri dischetti, con programmi da Aminet
- ScreenMode: MonitorSpec e DIPF giusti, GTSL_DispFunc; -I trova i set di icone nei dischi montati
- NewIcons46.lha negli zip di Windows e macOS; LOCALE: sul disco del programma
- MultiView mostra i documenti AmigaGuide; simboli Latin-1 nel font 8x8
- Logo di ami68x: icona di ami68x.exe, delle finestre e del README

### English

What is new:
- tools/crea-hdf-wb31.py: an HDF with AmigaOS 3.1 from your own floppies, with programs from Aminet
- ScreenMode: correct MonitorSpec and DIPF, GTSL_DispFunc; -I finds icon sets on mounted disks
- NewIcons46.lha in the Windows and macOS zips; LOCALE: on the program's disk
- MultiView shows AmigaGuide documents; Latin-1 symbols in the 8x8 font
- ami68x logo: icon for ami68x.exe, the windows and the README

## v0.2.7

### Italiano

Novità:
- ToolManager 2.1 funziona per intero: dock con testo o con le icone dei programmi (a colori con i temi -I), voci nel menu Strumenti del Workbench, AppIcon, avvio dei programmi da Workbench o da CLI
- GadTools: CreateMenus accetta liste di sole voci (il menu Strumenti del Workbench)
- dos.library: NewLoadSeg
- CON: con l'opzione AUTO apre la finestra solo alla prima lettura o scrittura (niente più finestre Console vuote)

Download: ami68x-windows.zip (Windows x64) e ami68x-macos.zip (macOS: Intel, e Apple Silicon con Rosetta 2), allegati automaticamente

### English

What's new:
- ToolManager 2.1 works in full: dock with text or with program icons (in colour with the -I themes), items in the Workbench Strumenti (Tools) menu, AppIcons, launching programs from the Workbench or from the CLI
- GadTools: CreateMenus accepts lists made only of items (the Workbench Strumenti (Tools) menu)
- dos.library: NewLoadSeg
- CON: with the AUTO option opens the window only on the first read or write (no more empty Console windows)

Download: ami68x-windows.zip (Windows x64) and ami68x-macos.zip (macOS: Intel, and Apple Silicon with Rosetta 2), attached automatically

## v0.2.6

### Italiano

Novità:
- Avvio di un disco intero: `ami68x -M DH0=disco.hdf DH0:` esegue la Startup-Sequence con un interprete di script nativo (If/Skip/Execute, variabili, Path, Assign ADD)
- L'Installer di AmigaOS 3.1 gira: si installa il Workbench dai propri dischetti su un HDF
- Workbench in italiano dal disco (locale.library + locale.prefs), sfondi da WBPattern all'avvio
- Provati: Directory Opus 5, ToolManager, MUI 3.8, NoWinED, MagicMenu prefs, SnoopDos, iTidy
- Nuova build per macOS (ami68x-macos.zip): x86-64 con JIT, su Apple Silicon tramite Rosetta 2, su Intel nativa

Allegati (aggiunti in automatico dopo la pubblicazione): ami68x-windows.zip, ami68x-macos.zip

### English

What's new:
- Booting a whole disk: `ami68x -M DH0=disco.hdf DH0:` runs the Startup-Sequence with a native script interpreter (If/Skip/Execute, variables, Path, Assign ADD)
- The AmigaOS 3.1 Installer runs: you can install the Workbench from your own floppies onto an HDF
- Workbench in Italian from the disk (locale.library + locale.prefs), backdrops from WBPattern at startup
- Tested: Directory Opus 5, ToolManager, MUI 3.8, NoWinED, MagicMenu prefs, SnoopDos, iTidy
- New build for macOS (ami68x-macos.zip): x86-64 with JIT, on Apple Silicon through Rosetta 2, native on Intel

Attachments (added automatically after publishing): ami68x-windows.zip, ami68x-macos.zip

## v0.2.5

### Italiano

Novità:
- Temi di icone: NewIcons e GlowIcons da Aminet con -I

### English

What is new:
- Icon themes: NewIcons and GlowIcons from Aminet with -I

## v0.2.4

### Italiano

Personal Paint 7.1 gira su ami68x: disegno, menu, salvataggio IFF e caricamento immagini.

- ExecBase->MemList con la memoria chip e fast
- draco.resource: nessun chip custom, si disegna con la CPU
- layer creati dal programma (CreateUpfrontLayer...), BltTemplate, ExtendFont, GetPrefs
- BltBitMap nella BitMap dello schermo vede anche le finestre
- tasti alla finestra attiva
- anche: WBPattern dal dischetto Extras con sfondi aggiornati subito

Personal Paint non è incluso (licenza Cloanto per uso privato)

### English

Personal Paint 7.1 runs on ami68x: drawing, menus, IFF saving and image loading.

- ExecBase->MemList with chip and fast memory
- draco.resource: no custom chips, drawing is done with the CPU
- layers created by the program (CreateUpfrontLayer...), BltTemplate, ExtendFont, GetPrefs
- BltBitMap into the screen BitMap also sees the windows
- keys go to the active window
- also: WBPattern from the Extras floppy with backdrops updated immediately

Personal Paint is not included (Cloanto licence for private use)

## v0.2.3

### Italiano

Novità:
- IPrefs con LoadWB, StartNotify e sfondi delle finestre

### English

What is new:
- IPrefs with LoadWB, StartNotify and window backdrops

## v0.2.2

### Italiano

Novità:
- Gli ADF e gli HDF nella cartella Work: compaiono sul Workbench come dischi inseriti (DF1:, DF2:..., DH0:...); con -n non vengono montati.
- Icone a colori: GlowIcon (il formato di AmigaOS 3.5/3.2) e NewIcons nei loro colori veri, con la trasparenza, anche mentre si trascinano. Non serve Picasso96.
- Gadget di zoom sulle finestre (WA_Zoom, ZipWindow).
- Trascinando un'icona fuori dalle finestre Amiga il rilascio del mouse non si perde più.

Scarica ami68x-windows.zip qui sotto (viene allegato in automatico pochi minuti dopo la pubblicazione)

### English

What's new:
- ADFs and HDFs in the Work: folder appear on the Workbench as inserted disks (DF1:, DF2:..., DH0:...); with -n they are not mounted.
- Colour icons: GlowIcons (the AmigaOS 3.5/3.2 format) and NewIcons in their true colours, with transparency, even while being dragged. Picasso96 is not needed.
- Zoom gadget on windows (WA_Zoom, ZipWindow).
- When dragging an icon outside the Amiga windows, the mouse release is no longer lost.

Download ami68x-windows.zip below (it is attached automatically a few minutes after publishing)

## v0.2.1

### Italiano

Novità per Windows:

- menu a comparsa vicino al puntatore (pulsante destro); escono dalla finestra Amiga e passano sopra le altre finestre di Windows. Con -b tornano sulla barra del titolo
- doppio clic affidabile: il clic che attiva una finestra non va più perso
- la finestra principale del Workbench ha gli slider
- MultiView apre anche i file di testo
- il dischetto ADF viene caricato in memoria all'avvio: i cassetti si aprono senza attese

Scarica ami68x-windows.zip (viene allegato dopo la pubblicazione) e leggi LEGGIMI.txt

### English

What's new for Windows:

- pop-up menus next to the pointer (right mouse button); they extend outside the Amiga window and over the other Windows windows. With -b they go back to the title bar
- reliable double-click: the click that activates a window is no longer lost
- the main Workbench window has sliders
- MultiView also opens text files
- the ADF floppy is loaded into memory at startup: drawers open without any wait

Download ami68x-windows.zip (it is attached after publishing) and read LEGGIMI.txt

## v0.2.0

### Italiano

Novità della 0.2.0:

- Finestre Amiga senza cornice di Windows: si spostano dalla barra del titolo, si ridimensionano col gadget in basso a destra, il gadget di profondità le porta sopra o sotto (set AMI68X_HOSTFRAME=1 per riavere la cornice).
- Menu in cima allo schermo, come su Amiga.
- Le icone del Workbench si trascinano (GEL di graphics).
- Lo scorrimento e il ridimensionamento non rovinano più la finestra.
- Shell e MultiView partono dal Workbench; la cartella di ami68x.exe diventa Work:.
- libs/icon.library di IconLib 46.4 (freeware, sperimentale, con -L icon.library).

Scarica ami68x-windows.zip (allegato automaticamente qui sotto pochi minuti dopo la pubblicazione)

### English

What's new in 0.2.0:

- Amiga windows without the Windows frame: move them by the title bar, resize them with the gadget at the bottom right, the depth gadget brings them to the front or sends them to the back (set AMI68X_HOSTFRAME=1 to get the frame back).
- Menus at the top of the screen, as on the Amiga.
- Workbench icons can be dragged (graphics GELs).
- Scrolling and resizing no longer corrupt the window.
- Shell and MultiView start from the Workbench; the folder of ami68x.exe becomes Work:.
- libs/icon.library from IconLib 46.4 (freeware, experimental, with -L icon.library).

Download ami68x-windows.zip (attached automatically below a few minutes after publishing)

## v0.1.0

### Italiano

ami68x per Windows a 64 bit (Intel/AMD).

**ami68x-windows.zip** contiene:
- `ami68x.exe`: un file unico, niente da installare (SDL2 e libpng sono dentro, usa solo DLL di sistema)
- `libs/workbench.library`: la 40.5 di Cloanto, offerta in download gratuito su [amigaforever.com](https://www.amigaforever.com/classic/download/); i diritti restano di Cloanto
- `LEGGIMI.txt`: istruzioni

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

### English

ami68x for 64-bit Windows (Intel/AMD).

**ami68x-windows.zip** contains:
- `ami68x.exe`: a single file, nothing to install (SDL2 and libpng are built in, it uses only system DLLs)
- `libs/workbench.library`: version 40.5 from Cloanto, offered as a free download at [amigaforever.com](https://www.amigaforever.com/classic/download/); the rights remain with Cloanto
- `LEGGIMI.txt`: instructions

From the Command Prompt or from PowerShell, in the folder of `ami68x.exe`:

```
ami68x.exe amiga_program [arguments...]
ami68x.exe -L workbench.library -A LIBS=libs -M DF0=Workbench.adf DF0:C/LoadWB
ami68x.exe -M DF0=Workbench.adf DF0:C/Dir DF0: ALL
```

The Workbench floppy (ADF) is not included: you need your own.

Windows may warn that the program is not signed (SmartScreen): "More info" → "Run anyway".

What's in it: 68000/68020/68881 CPU with x86-64 JIT, multitasking exec/dos, Intuition and GadTools with native windows, ASL, BOOPSI, fonts, icon.library, audio, datatypes, MUI, reqtools, AmigaDOS handlers, ADF/HDF floppies and hard disks, the real Workbench 3.1 from `workbench.library`.

Limitations: Workbench icons cannot be dragged yet; no programs that access the Amiga hardware directly (those need a full emulator).
