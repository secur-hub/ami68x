#!/bin/sh
# Build the Intuition (and shared library) test programs with vbcc (running under ami68x) and the
# official NDK headers, then run them headless with scripted input.
# Needs, extracted under tests/aminet/: vbcc_bin_amigaos68k, vbcc_target_m68k-amiga
# and NDK3.2 (all from Aminet).
cd "$(dirname "$0")/.."
A=${AMI68X:-$PWD/ami68x}
V=$PWD/tests/aminet/vbcc_bin_amigaos68k/vbcc_bin_amigaos68k
T=$PWD/tests/aminet/vbcc_target_m68k-amiga/vbcc_target_m68k-amigaos/targets/m68k-amigaos
N=$PWD/tests/aminet/NDK3.2/Include_H
for d in "$V" "$T" "$N"; do
    [ -d "$d" ] || { echo "skip: $d missing (see tests/run_gui.sh)"; exit 0; }
done
W=$(mktemp -d)
R=$PWD
cp tests/vbcc/finestra.c tests/vbcc/schermo.c tests/vbcc/menu.c tests/vbcc/magico.c tests/vbcc/gadtools.c tests/vbcc/asl.c tests/vbcc/provalib.c tests/vbcc/provalib.s tests/vbcc/provadev.c tests/vbcc/provadev.s tests/vbcc/boopsi.c tests/vbcc/tastiera.c tests/vbcc/processi.c tests/vbcc/font.c tests/vbcc/livelli.c tests/vbcc/regioni.c tests/vbcc/icone.c tests/vbcc/smcflag.s tests/vbcc/bcplcon.s tests/vbcc/console.c tests/vbcc/rtg.c tests/vbcc/suono.c tests/vbcc/datatipi.c tests/vbcc/pacchetti.c tests/vbcc/priorita.c tests/vbcc/ruota.c tests/vbcc/gestore.c tests/vbcc/memoria.c tests/vbcc/start.s tests/vbcc/leggi.c tests/vbcc/disco.c tests/vbcc/ramdue.c tests/vbcc/sudisco.c tests/vbcc/eco.c tests/vbcc/comandi.c tests/vbcc/volumi.c tests/vbcc/colori.c tests/vbcc/sfondi.c tests/vbcc/risoluzione.c tests/vbcc/pittura.c tests/vbcc/temi.c tests/vbcc/richiesta.c tests/vbcc/vista.c tests/vbcc/mezzetinte.c tests/vbcc/protezione.c tests/vbcc/hardware.s "$W"/
cd "$W" || exit 1
for p in finestra schermo menu magico gadtools asl provalib provadev boopsi tastiera processi font livelli regioni icone console rtg suono datatipi pacchetti priorita ruota gestore leggi disco ramdue sudisco eco comandi volumi colori sfondi risoluzione pittura temi richiesta vista mezzetinte protezione; do
    "$A" -A vbcc="$V" -A vincludeos3="$T/include" -A vlibos3="$T/lib" -A NDK="$N" \
        "$V/bin/vc" -c99 -Ivincludeos3: -INDK: $p.c -o $p -lamiga >vc.log 2>&1 || { echo "FAIL: vc $p"; cat vc.log; exit 1; }
done
# an AmigaDOS handler, built without vbcc's startup code: AmigaDOS starts it
"$A" -A vbcc="$V" -A vincludeos3="$T/include" -A vlibos3="$T/lib" -A NDK="$N" \
    "$V/bin/vc" -c99 -Ivincludeos3: -INDK: -nostdlib start.s memoria.c -o memoria >/dev/null 2>&1 || { echo "FAIL: vc memoria"; exit 1; }
status=0
mkdir -p libs devs
"$A" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o libs/prova.library provalib.s >/dev/null || { echo "FAIL: vasm provalib"; exit 1; }
"$A" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o devs/prova.device provadev.s >/dev/null || { echo "FAIL: vasm provadev"; exit 1; }
"$A" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o hardware hardware.s >/dev/null || { echo "FAIL: vasm hardware"; exit 1; }
mkdir -p dati/Documenti dati/Immagini
printf 'ciao\n' > dati/leggimi.txt; printf '12345678901234567890' > dati/note.txt
head -c 3000 /dev/zero > dati/programma; : > dati/programma.info; : > dati/Documenti/lettera.txt
check() {   # program, expected output line, events
    out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_REQUEST=0 AMI68X_EVENTS="$3" timeout 30 "$A" -A dati="$W/dati" -A LIBS="$W/libs" -A DEVS="$W/devs" "$1" 2>/dev/null)
    if echo "$out" | grep -qF "$2"; then echo "ok    $1: $2"; else echo "FAIL  $1: expected \"$2\""; echo "$out"; status=1; fi
}
EV1="300:click:60:125;500:key:x;700:click:45:146;900:click:45:146;1100:close"
check finestra "clic in 60,125" "$EV1"
check finestra "limiti: 1 0 0, minimo 10,50 massimo 0" "$EV1"
check finestra "tasto 'x'" "$EV1"
check finestra "bottone premuto (2)" "$EV1"
check finestra "fine" "$EV1"
# what small Workbench games read from the hardware: a TRAP through their
# own vector, CIA-A's fire buttons and TOD, JOY1DAT, POTGOR, lowlevel.library
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none timeout 30 "$A" hardware 2>&1)
n=$(echo "$out" | grep -c ": ok$")
if [ "$n" = 9 ]; then echo "ok    hardware: TRAP, CIA, JOY1DAT, POTGOR, TOD, lowlevel.library ($n/9)"; else echo "FAIL  hardware: $n/9"; echo "$out"; status=1; fi
# a release that went astray (over another program's window, as the game a
# double click starts): the window gets it when the pointer moves with no
# button or at the next press, where the pointer last was
EVL="300:down:60:125;400:lost;500:move:90:125;600:down:70:110;700:lost;800:down:80:100;900:up:80:100;1100:close"
got=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_REQUEST=0 AMI68X_EVENTS="$EVL" timeout 30 "$A" finestra 2>/dev/null | grep -E "^(clic|rilascio) in" | tr '\n' ';')
want="clic in 60,125;rilascio in 60,125;clic in 70,110;rilascio in 70,110;clic in 80,100;rilascio in 80,100;"
if [ "$got" = "$want" ]; then echo "ok    finestra: rilascio perso consegnato alla finestra"; else echo "FAIL  finestra: rilascio perso: $got"; status=1; fi
EV2="1800:click:141:222;1900:key:bs;2000:key:O;2100:key:K;2200:key:return;2400:click:200:150"
check schermo "animazione finita" "$EV2"
check schermo "testo inserito: \"OKscrivi qui\"" "$EV2"
check schermo "fine" "$EV2"
# the menu bar on the window's title bar (-b)
export AMI68X_MENUS=bar
EV3="300:rdown:20:5;350:move:20:15;400:rup:20:15;600:amiga:o;800:rdown:100:5;850:move:100:40;900:move:170:50;1000:rup:170:50;1200:rdown:100:5;1250:move:100:52;1300:rup:100:52;1500:rdown:100:5;1550:move:100:25;1600:rup:100:25;1800:amiga:q"
check menu "solo voci: 2" "$EV3"
check menu "menu 0 voce 0 sub 31: Nuovo" "$EV3"
check menu "menu 0 voce 1 sub 31: Apri" "$EV3"
check menu "menu 1 voce 3 sub 1: Lento [spuntato]" "$EV3"
check menu "menu 1 voce 4 sub 31: Griglia [spuntato]" "$EV3"
check menu "nessuna voce" "$EV3"
check menu "menu 0 voce 3 sub 31: Esci" "$EV3"
unset AMI68X_MENUS
# pop-up menus (the default): the titles in a column at the pointer, the items beside them;
# a quick right click leaves them open and a click chooses
EV3P="300:rdown:40:40;350:move:41:41;400:move:150:50;500:rup:150:50;700:rclick:40:40;800:move:41:51;900:move:150:50;1000:click:150:50;1300:amiga:q"
check menu "menu 0 voce 1 sub 31: Apri" "$EV3P"
check menu "menu 1 voce 0 sub 31: Taglia" "$EV3P"
# a commodity called MagicMenu: the menus follow its preferences, while it is active.
# mm "name=value;..." events [argument]: what the program printed, in $out
mkdir -p mmenv mmsnap
mm() {
    { printf 'MagicMenu/2:\n\tMenuType=0x02\n\tEnabled=Yes\n\tKCEnabled=Yes\n\tKCKeyStr="ramiga space"\n\tPDCenterBox=0x01\n\tPUCenterBox=0x01\n'
      printf '%s\n' "$1" | tr ';' '\n' | sed 's/^/\t/'; echo '#'; } > mmenv/MagicMenu.prefs
    out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_REQUEST=0 AMI68X_SNAPDIR="$W/mmsnap" AMI68X_EVENTS="$2" timeout 30 "$A" -A ENV="$W/mmenv" magico $3 2>/dev/null)
}
mmis() {   # name, the menu messages expected
    got=$(echo "$out" | grep -E "^(menu|nessuna|preferenze|comando|esito)" | tr '\n' ';')
    if [ "$got" = "$2" ]; then echo "ok    magico: $1"; else echo "FAIL  magico: $1: $got"; echo "$out"; status=1; fi
}
U="comando: tipo 64, 25;"     # the second broker of the same name: the first is told
MC="PDLook=0x02;PULook=0x02;PUDrawFrames=0x02;PUCastShadows=0x02;PUShadowDist=0x03;PUShadowInt=0x32"
MC="$MC;Background.R=0x20202020;Background.G=0x40404040;Background.B=0x80808080;Fill.R=0xA0A0A0A0;Fill.G=0x30303030;Fill.B=0x10101010"
MC="$MC;LightEdge.R=0xFFFFFFFF;LightEdge.G=0xFFFFFFFF;LightEdge.B=0x00000000;ShadowCol.R=0x01010101;ShadowCol.G=0x02020202;ShadowCol.B=0x03030303"
mm "$MC" "300:rclick:40:60;600:rdown:40:40;650:move:60:41;700:move:150:50;800:rup:150:50;1000:rdown:20:5;1050:move:30:5;1100:move:30:20;1200:rup:30:20;1500:close"
mmis "tieni premuto: il clic veloce chiude, a comparsa e a tendina" "${U}nessuna voce;menu 0 voce 1 sub 31: Apri;menu 0 voce 0 sub 31: Nuovo;"
for e in "broker: si, errore 0, tipo 6" "attivo prima: 0, poi: 1" "doppione: no, errore 2" \
         'elenco: 1, Magic Menu "Una prova" "Non fa nulla" stato 2' "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    magico: $e"; else echo "FAIL  magico: expected \"$e\""; echo "$out"; status=1; fi
done
mm "$MC;PUMode=0x01" "300:rdown:40:40;400:rup:40:40;500:move:41:51;600:move:150:50;800:click:150:50;1200:rclick:40:40;1300:rclick:45:45;1500:rclick:40:40;1600:move:41:51;1700:move:150:76;1800:move:205:78;1900:click:220:88;2200:close"
mmis "persistente: sceglie il tasto sinistro, il destro chiude" "${U}menu 1 voce 0 sub 31: Taglia;nessuna voce;menu 1 voce 3 sub 1: Lento;"
mm "$MC;PUMode=0x02" "300:rclick:40:40;400:move:41:51;500:move:150:76;600:move:300:200;700:click:300:200;900:rclick:40:40;1000:move:41:51;1050:move:150:76;1100:click:150:76;1200:move:190:76;1250:move:205:78;1300:click:220:88;1600:close"
mmis "il sottomenu si apre al clic" "${U}nessuna voce;menu 1 voce 3 sub 1: Lento;"
mm "$MC;PUOpenDelay=0x0A" "300:rdown:40:40;400:move:150:50;500:rup:150:50;800:rdown:40:40;2400:move:150:50;2500:rup:150:50;2800:close"
mmis "ritardo di apertura" "${U}nessuna voce;menu 0 voce 1 sub 31: Apri;"
mm "$MC" "300:key:t;600:rclick:40:60;700:move:30:5;800:move:30:20;900:click:30:20;1200:close"
mmis "preferenze nuove da un messaggio: solo a tendina, persistente" "${U}preferenze nuove;menu 0 voce 0 sub 31: Nuovo;"
mm "$MC" "300:key:d;600:rclick:40:40;700:move:41:51;800:click:150:50;1000:key:e;1300:rclick:40:40;1600:key:x;1900:rclick:40:40;2000:click:150:50;2300:close"
mmis "disattivato o tolto: i menu di ami68x" "${U}esito 0;comando: tipo 64, 15;menu 1 voce 0 sub 31: Taglia;esito 0;comando: tipo 64, 17;nessuna voce;comando a nessuno: -1;menu 0 voce 1 sub 31: Apri;"
mm "$MC" "300:raw:40:80;400:raw:4E;500:raw:4D;600:raw:4D;700:raw:4E;800:raw:4D;900:raw:44;1100:raw:40:80;1200:raw:45;1500:close"
mmis "da tastiera" "${U}menu 1 voce 3 sub 1: Lento;nessuna voce;"
mm "$MC;Enabled=No" "300:rclick:40:40;400:click:150:50;700:close"
mmis "non abilitato nelle preferenze" "${U}menu 0 voce 1 sub 31: Apri;"
mm "$MC" "300:rdown:40:40;400:move:130:40;500:snap:mm;600:rup:130:40;900:close"
if python3 -c "import PIL" 2>/dev/null; then
    # from the corner of the column of titles, wherever the window is on the desktop:
    # the edge, the title and the entry chosen, the others, the shadow of both boxes
    python3 -I - mmsnap/mm-menu.bmp <<'PY' || status=1
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
w, h = im.size
d = im.tobytes()
at = lambda x, y: d[(y * w + x) * 3:(y * w + x) * 3 + 3].hex()
x0, y0 = next(((x, y) for x in range(w) for y in range(h) if at(x, y) == "ffff00"), (0, 0))
got = [at(x0 + x, y0 + y) for x, y in ((0, 10), (73, 7), (148, 7), (4, 15), (148, 17), (5, 28), (190, 37), (148, 41))]
want = ["ffff00", "a03010", "a03010", "204080", "204080", "010203", "010203", "010203"]
print("ok    magico: colori, cornice e ombra delle preferenze" if got == want else "FAIL  magico: colori da %d,%d: %s" % (x0, y0, got))
sys.exit(got != want)
PY
    # on a true-colour screen: seen through, and the shadow darkens what is there
    mm "$MC;PUBackground=0x02" "300:rdown:40:40;400:move:130:40;500:snap:mmtc;600:rup:130:40;900:close" schermo
    mmis "a comparsa su uno schermo a 24 bit" "${U}menu 0 voce 0 sub 31: Nuovo;"
    python3 -I - mmsnap/mmtc.bmp <<'PY' || status=1
import sys
from PIL import Image
px = Image.open(sys.argv[1]).convert("RGB").getpixel
c = px((290, 130))
near = lambda a, b: all(abs(x - y) <= 2 for x, y in zip(a, b))
bad = 0
for n, at, want in (("trasparenza", (200, 70), [(x + y) // 2 for x, y in zip(c, (0x20, 0x40, 0x80))]), ("ombra", (242, 90), [x // 2 for x in c])):
    ok = near(px(at), want)
    bad |= not ok
    print("%s  magico: %s a 24 bit%s" % ("ok  " if ok else "FAIL", n, "" if ok else ": %s, expected %s" % (px(at), want)))
sys.exit(bad)
PY
fi
# GadTools: button, checkbox (disables the button), cycle, mx, string, integer,
# slider drag, scroller arrow, listview, palette
EV4="300:click:65:25;400:click:212:25;450:click:65:25;500:click:212:25;600:click:355:25;700:click:77:66"
EV4="$EV4;800:click:245:49;850:key:bs;860:key:bs;870:key:bs;880:key:bs;890:key:bs;900:key:A;910:key:m;920:key:i;930:key:return"
EV4="$EV4;1000:click:240:67;1010:key:bs;1020:key:bs;1030:key:7;1040:key:return"
EV4="$EV4;1100:down:170:92;1150:move:200:92;1200:move:250:92;1250:up:250:92;1300:click:242:109;1350:click:242:109"
EV4="$EV4;1400:click:325:88;1500:click:164:128;1700:close"
for e in "bottone Salva" "checkbox -> 0" "checkbox -> 1" "cycle -> Medio" "mx -> Blu" "stringa -> Amia" \
         "intero -> 7" "slider -> 64" "scroller -> 2" "lista -> 3 Marte" "palette -> 4" "volume finale 64, eventi 12" \
         "DispFunc: chiamata"; do
    check gadtools "$e" "$EV4"
done
# ASL: file requester (enter a drawer, Parent, pattern, double click), multi-select
# with Shift, font requester (size, style, mode, pens), screen mode requester
EV5="300:click:30:21;500:click:203:186;600:click:200:134;610:key:bs;620:key:bs;630:key:#?.txt;640:key:return;700:click:30:48;750:click:30:48"
EV5="$EV5;1000:click:30:39;1100:sclick:30:57;1200:click:45:186"
EV5="$EV5;1500:click:265:29;1550:click:57:157;1600:click:200:173;1650:click:120:188;1700:click:248:188;1800:click:48:211"
EV5="$EV5;2100:click:60:48;2150:click:260:144;2200:click:190:160;2250:click:132:175;2350:click:48:191"
for e in 'file: drawer "dati:" file "note.txt" -> dati:note.txt (pattern #?.txt)' "multi: 2 file" "  dati:leggimi.txt" "  dati:programma" \
         "font: topaz.font 9 stile 2 penne 4/2 modo 1" "schermo: id \$00021004 320x512 profondita' 8 overscan 2 autoscroll 1"; do
    check asl "$e" "$EV5"
done
check asl "schermo: annullato" "300:key:esc;500:key:esc;700:key:esc;900:click:200:5;950:key:esc"
# a 68k shared library loaded from LIBS: through its RomTag
for e in "aperta: prova.library versione 2.1, aperture 1" "somma 40+2 = 42" "saluto: ciao dal codice 68k" "chiamate: 2" \
         "versione 3: rifiutata" "seconda apertura: stessa base, aperture 2" "aperture dopo chiusura: 0"; do
    check provalib "$e" ""
done
# a 68k exec device loaded from DEVS:
for e in "unita' 1 rifiutata" "device: prova.device v1, aperture 1" "DoIO: errore 0, letti 20: dati dal device 68k" \
         "CMD_WRITE: errore -3" "SendIO+WaitIO: dati"; do
    check provadev "$e" ""
done
# BOOPSI: frbuttonclass, toggle buttongclass with a sysiclass image, a class
# written in C (68k dispatcher), propgclass -> modelclass -> icclass ->
# strgclass and IDCMP_IDCMPUPDATE, strgclass editing, a classic PROPGADGET
EV6="300:click:65:27;400:click:142:27;500:click:142:27;600:click:210:27;650:click:210:27"
EV6="$EV6;700:down:30:75;750:move:90:75;800:move:140:75;850:up:140:75"
EV6="$EV6;900:click:300:75;910:key:bs;920:key:bs;930:key:bs;940:key:77;950:key:return;1000:down:428:30;1050:move:428:60;1100:up:428:60"
EV6="$EV6;1150:down:210:27;1160:key:up;1450:up:210:27;1500:click:335:112;1550:click:270:112;1700:close"
for e in "classe creata, istanza a 72" "premi" "toggle -> 1 (codice 1)" "toggle -> 0 (codice 0)" "contatore -> 41 (attributo 41)" \
         "contatore -> 42 (attributo 42)" "prop -> 46" "stringa -> 77" "prop classico -> 8" \
         "aggiornamenti idcmp: si, ultimo top 46, stringa 77" "dopo SetGadgetAttrs: stringa 50" "FreeClass: ok" \
         "gruppo: 250,105 110x14" "contatore -> 53 (attributo 53)" "tick del timer ricevuti" \
         "gruppo -> membro 22" "gruppo -> membro 21"; do
    check boopsi "$e" "$EV6"
done
# console.device as a library (RawKeyConvert), layers.library, locale.library
for e in "tasto \$20 qual \$0 -> 'a' (1)" "tasto \$20 qual \$1 -> 'A' (1)" "tasto \$01 qual \$2 -> '!' (1)" \
         "tasto \$20 qual \$8 -> \$01 (1)" "tasto \$4c qual \$0 -> \$9b 'A' (2)" "tasto \$50 qual \$0 -> \$9b '0' '~' (3)" \
         "tasto \$a0 qual \$0 -> (0)" "layers ok, locale ok" "IsDigit('7') si, GetCatalogStr: predefinita" \
         "ix 'control': 0, 1 00/0000 0008/7fff 0, no, bordi ok" "ix 'control': 0, 1 00/0000 0008/7fff 0, si, bordi ok" \
         "ix '-repeat shift up': 0, 1 4c/ffff 0003/7dff 1, si, bordi ok" "ix 'rawkey lalt f10': 0, 1 59/ffff 0010/7fff 0, no, bordi ok" \
         "ix '-upstroke ralt A': 0, 1 20/ff7f 0023/7fff 1, si, bordi ok" "ix 'alt boh': -1,"; do
    check tastiera "$e" ""
done
# multitasking: CreateNewProc, messages, FindTask, NP_ExitCode, CreateTask
# ping-pong, asynchronous timer.device, SYS_Asynch and Run
for e in "processo creato: si" "FindTask trova il figlio: si" "figlio: parto" "il figlio ha lavorato durante Delay: si" \
         "somma dal figlio: 705082704" "figlio: fine" "codice di uscita del figlio: 107" "figlio terminato: si" \
         "ping-pong: 5 scambi" "timer in corso subito dopo SendIO: si" "timer scaduto: si, errore 0" "AbortIO: errore -2" \
         "FindResident: niente 1, workbench.task 1" "LoadWB 1.3: risposta 1, StartWorkbench(1,1234)" \
         "SystemTags asincrono: 0" "uscita del comando: asincrono" "[CLI " "uscita di Run: run" "fine"; do
    check processi "$e" ""
done
# overlapping windows on a custom screen: drag by the title bar, depth gadget,
# size gadget; the composed screen is checked pixel by pixel
EV7="300:snap:l1;400:down:@120:65;450:move:@170:105;500:up:@170:105;600:snap:l2;700:click:@262:105;800:snap:l3"
EV7="$EV7;900:down:@275:185;950:move:@245:165;1000:up:@245:165;1100:snap:l4;1200:close"
for e in "A in 10,20  B in 80,60" "B ora in 130,100 dimensioni 150x90" "B ora in 130,100 dimensioni 120x70" "dopo MoveWindow: A in 110,20" "fine"; do
    check livelli "$e" "$EV7"
done
mkdir -p snap
SDL_VIDEODRIVER=dummy AMI68X_SNAPDIR="$W/snap" AMI68X_EVENTS="$EV7" timeout 30 "$A" livelli >/dev/null 2>&1
if python3 -c "import PIL" 2>/dev/null; then
    python3 - "$W/snap" <<'PY' || status=1
import sys
from PIL import Image
d = sys.argv[1]
px = lambda n, x, y: Image.open("%s/%s.bmp" % (d, n)).convert("RGB").getpixel((x, y))
green, blue = (85, 221, 85), (0, 68, 221)
tests = [("B sopra A", px("l1", 150, 105) == green),
         ("A ricompare dove B era sopra", px("l2", 100, 90) == blue),
         ("B trascinata: la sua barra in 135,105", px("l2", 135, 105) not in (green, blue)),
         ("gadget di profondita': A davanti a B", px("l3", 135, 105) == blue),
         ("B ancora visibile dietro A", px("l3", 200, 150) == green),
         ("B ridimensionata", px("l3", 240, 160) == green and px("l4", 240, 160) != green)]
bad = 0
for name, ok in tests:
    print("%s livelli: %s" % ("ok   " if ok else "FAIL ", name))
    bad += not ok
sys.exit(1 if bad else 0)
PY
fi

# regions (the expected values come from a pixel-set computation) and InstallClipRegion
for e in "or: area 17500, limiti 0,0-149,149" "and: area 8750, limiti 25,25-124,124" "xor: area 10000, limiti 0,0-124,124" \
         "clear: area 5875, limiti 25,60-124,124" "or regioni: area 24250, limiti 25,0-199,199" \
         "and regioni: area 3000, limiti 50,100-199,119" "xor regioni: area 1000, limiti 0,100-49,119" \
         "dentro la regione: 3 3, fuori: 0 0" "linea solo nella regione: 2 0 2" "senza regione si disegna ovunque: 1"; do
    check regioni "$e" ""
done

# icon.library and the Workbench start (ami68x -w): icons made by tools/gen_icon.py
python3 "$OLDPWD/tools/gen_icon.py" icone --stack 20000 --tt "COLORE=rosso|verde" --tt "VELOCE" --tt "(DISATTIVO=1)"
echo testo > lettera.txt
python3 "$OLDPWD/tools/gen_icon.py" lettera.txt --type project --tool "SYS:Utilities/MultiView"
out=$(AMI68X_CONSOLE=terminal timeout 30 "$A" -w icone lettera.txt 2>&1)   # its CON: output on the terminal
for e in "avviato da Workbench con 2 argomenti" "argomento 0: SYS:icone" "argomento 1: SYS:lettera.txt" \
         "icona: tipo 3, stack 20000, 32x12" "tooltype COLORE = \"rosso|verde\"" "tooltype VELOCE = \"\"" \
         "tooltype ASSENTE assente" "MatchToolValue rosso: si" "MatchToolValue giallo: no" \
         "progetto: tipo 4, default tool \"SYS:Utilities/MultiView\"" "copia: letta, tooltype conservati" \
         "DeleteDiskObject: ok" "icona predefinita: tipo 2" "GetDiskObjectNew di un cassetto: tipo 2" \
         "GetDiskObjectNew di un volume: tipo 1"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    icone -w: $e"; else echo "FAIL  icone -w: expected \"$e\""; echo "$out"; status=1; fi
done
check icone "avviato da CLI" ""

# colour icons: a GlowIcon and a NewIcon drawn in their own colours (the
# selected GlowIcon darker), over the window's background where they are clear;
# a GlowIcon written by PutDiskObject keeps its colours
python3 "$OLDPWD/tools/gen_icon.py" dati/glow --glow
python3 "$OLDPWD/tools/gen_icon.py" dati/newicon --newicon
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none timeout 30 "$A" -A dati="$W/dati" colori 2>/dev/null)
for e in "icona dati/glow: 40x30" "icona dati/newicon: 40x30" \
         "glow: sopra c86432, sotto 32a0c8, bordo 8040c0, angolo aaaaaa" \
         "glow scelta: sopra 7d3e1f, sotto 1f647d, bordo 502878, angolo aaaaaa" \
         "newicon: sopra c86432, sotto 32a0c8, bordo 8040c0, angolo aaaaaa" \
         "icona T:copia_glow: 40x30" "copia: sopra c86432, sotto 32a0c8, bordo 8040c0, angolo aaaaaa" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    colori: $e"; else echo "FAIL  colori: expected \"$e\""; echo "$out"; status=1; fi
done

# icon sets (-I): a directory and the same set in an LhA archive; of the two
# icons called prova the one in a directory called dati, as the program's is;
# the set's def_project and def_drawer for made-up icons, ami68x's own tool
mkdir -p tema/altro tema/dati tema/sys
python3 "$OLDPWD/tools/gen_icon.py" tema/altro/prova --newicon
python3 "$OLDPWD/tools/gen_icon.py" tema/dati/prova --glow
python3 "$OLDPWD/tools/gen_icon.py" tema/sys/def_project --type project --newicon
python3 "$OLDPWD/tools/gen_icon.py" tema/sys/def_drawer --type drawer --glow
python3 "$OLDPWD/tools/gen_lha.py" -C tema tema.lha altro/prova.info dati/prova.info sys/def_project.info sys/def_drawer.info
python3 "$OLDPWD/tools/gen_icon.py" dati/prova --pos 100,20 --tt TEMA=mio
echo dati > dati/senza
for set in tema tema.lha; do
    rm -f dati/copia.info
    out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none timeout 30 "$A" -v -I "$set" -A dati="$W/dati" temi 2>&1)
    for e in "icons: prova: dati/prova.info" "prova: tipo 3, 40x30, posto 116,35, cassetto no" "tooltype TEMA = \"mio\"" \
             "disegnata: sopra c86432, sotto 32a0c8, angolo aaaaaa" "copia: tipo 3, 32x12, posto 100,20" "copia TEMA = \"mio\"" \
             "senza icona: tipo 4, 40x30, senza posto" "senza icona: tool types nessuno" \
             "cassetto predefinito: tipo 2, 40x30, senza posto, cassetto si" "strumento predefinito: tipo 3, 32x12, senza posto" "fine"; do
        if echo "$out" | grep -qF "$e"; then echo "ok    temi $set: $e"; else echo "FAIL  temi $set: expected \"$e\""; echo "$out"; status=1; fi
    done
done

# window backgrounds: a WA_BackFill hook tiling a bitmap as workbench.library
# does (BltBitMap at screen coordinates), EraseRect through it, the frame left
# alone; the public screen list; file notification by signal and by message;
# a GADGHCOMP gadget complemented while pressed and restored on release, over
# imagery the program drew; cli_Module holds the running command's seglist
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="400:down:40:30;900:up:40:30" timeout 30 "$A" sfondi 2>/dev/null)
for e in "cli_Module: il comando stesso" "gadget premuto: 4" "gadget rilasciato: 3" "schermi pubblici: Workbench trovato" "hook chiamato: si, RastPort senza layer: si" \
         "sfondo: 2, punto della piastrella: 3" "cornice intatta: si" "dopo RectFill: 1" "dopo EraseRect: 2 (hook chiamato)" \
         "con una copia del RastPort: 3 3, fuori 2" \
         "StartNotify (segnale): si" "segnale senza modifiche: no" "segnale dopo la scrittura: si" "StartNotify (messaggio): si" \
         "messaggio iniziale: classe 40000000, codice 1234, richiesta giusta" "messaggio dopo DeleteFile: si" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    sfondi: $e"; else echo "FAIL  sfondi: expected \"$e\""; echo "$out"; status=1; fi
done

# the Workbench's resolution (Prefs/ScreenMode, as IPrefs hands it over), on a
# desktop of 1920 x 1080: every mode gives its own scale, at once, and the open
# windows follow it; between two pixels at a scale not whole, a mix of them
mkdir -p snap
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_DESKTOP=1920x1080 AMI68X_SNAPDIR="$W/snap" AMI68X_EVENTS="600:desktop;700:hostsnap:ris" timeout 30 "$A" risoluzione 2>&1)
for e in "all'inizio: 960x540" "RTG:800x600: 1068x601, piena 0,11 1068x590, angolo 760,480 200x60" \
         "HighRes: 640x360, piena 0,11 640x349, angolo 440,300 200x60" "RTG:1024x768: 1365x768, piena 0,11 1365x757, angolo 440,300 200x60" \
         "HighRes Laced: 960x540, piena 0,11 960x529, angolo 440,300 200x60" "SuperHighRes Laced: 1280x720, piena 0,11 1280x709" \
         "320x240: 640x360, piena 0,11 640x349" "1920x1200: 1920x1080, piena 0,11 1920x1069" "nessuna: 1920x1080, piena" \
         "RTG:640x480: 853x480, piena 0,11 853x469, angolo 440,300 200x60" "IDCMP_NEWSIZE: 8" \
         "desktop 853x480, scale 2.250" "window Angolo: 440,300 200x60" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    risoluzione: $e"; else echo "FAIL  risoluzione: expected \"$e\""; echo "$out"; status=1; fi
done
out=$(AMI68X_DESKTOP=1920x1080 SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none timeout 30 "$A" -z 1.5 risoluzione 2>/dev/null)
if echo "$out" | grep -qF "all'inizio: 1280x720"; then echo "ok    risoluzione: -z 1.5"; else echo "FAIL  risoluzione: -z 1.5"; echo "$out"; status=1; fi
if python3 -c "import PIL" 2>/dev/null; then
    python3 - "$W/snap/ris.bmp" <<'PY' || status=1
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
bg, ink = im.getpixel((40, 60))[0], im.getpixel((23, 60))[0]      # the line, column 10: host pixels 22.5 to 24.75
want = [bg, (bg + ink) / 2, ink, bg + (ink - bg) * 0.75, bg]
got = [im.getpixel((x, 60))[0] for x in range(21, 26)]
good = im.size == (450, 135) and bg != ink and all(abs(a - b) <= 2 for a, b in zip(got, want))
print("ok    risoluzione: scala 2.25, bordi in proporzione" if good else "FAIL  risoluzione: scala 2.25: %s %s, attesi %s" % (im.size, got, want))
sys.exit(not good)
PY
fi

# what a paint program needs: ExecBase->MemList with live free counts,
# resources and draco.resource (no custom chips), a layer of the program's own
# on a BitMap, BltTemplate, ExtendFont, GetPrefs, DrawEllipse without radius,
# BltBitMap into and out of a screen's BitMap meeting the windows on it, blits
# from a BitMap with BytesPerRow 0 (each line made taller: Deluxe Paint IV), a
# key reaching the active window rather than the one at the pointer
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="300:key:k" timeout 30 "$A" pittura 2>/dev/null)
for e in "MemList: chip si, fast si" "chip: tipo 10, limiti giusti si" "mh_Free cala con AllocMem: si" "e risale con FreeMem: si" \
         "draco.resource: si" "risorsa inesistente: no" "AddResource poi OpenResource: si" "dopo RemResource: sparita" \
         "CreateUpfrontLayer: si" "dentro il layer: 1, fuori: 0 0" "WritePixel nel layer (3,2): 2" "MoveLayer: 15,4" "DeleteLayer: fatto" \
         "BltTemplate: 3300 0033" "ellisse senza raggio: 2, piatta: 220" "ExtendFont: si" "estensione: si" "StripFont: si" \
         "GetPrefs: font 8, doppio clic 0.500000" "blit nella BitMap dello schermo: finestra 5, schermo 5, accanto 0" \
         "BltBitMap da BytesPerRow 0: 0000 0000 f00f f00f 0ff0 0ff0 0000" \
         "BltBitMapRastPort da BytesPerRow 0: 0000 0000 f00f f00f 0ff0 0ff0 0000" \
         "blit dalla BitMap dello schermo: 6 0" "tasto alla finestra attiva: si" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    pittura: $e"; else echo "FAIL  pittura: expected \"$e\""; echo "$out"; status=1; fi
done

# an Intuition requester (Request/EndRequest, as Deluxe Paint IV's own): its
# layer, REQSET, the window's gadgets blocked meanwhile, an ENDGADGET ending it
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="400:click:250:107;500:click:160:35;550:key:bs;600:key:42;700:click:70:57;1000:click:250:107;1300:close" timeout 30 "$A" richiesta 2>/dev/null)
for e in "Request: si, FirstRequest si, ReqCount 1" "ReqLayer: si" "disegno nel requester: 3" "REQSET: 1" \
         "gadget della finestra durante il requester: 0" "gadget del requester: 1, REQCLEAR: 1" \
         "LongInt senza Invio: 42" "dopo: FirstRequest no, ReqCount 0" "gadget della finestra dopo: 1" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    richiesta: $e"; else echo "FAIL  richiesta: expected \"$e\""; echo "$out"; status=1; fi
done

# a View of the program's own (Deluxe Paint plays its animations so):
# LoadView shows its BitMap, LoadView(ActiView) the screen again; AvailMem
# kept under -a; SetPrefs; printer.device printing into AMI68X_PRINTDIR
mkdir -p "$W/stampe" "$W/stampe2"
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_PRINTDIR="$W/stampe" AMI68X_SNAPDIR="$W/snap" AMI68X_EVENTS="400:snap:v1;1300:snap:v2" timeout 30 "$A" -a 30 vista 2>/dev/null)
for e in "ActiView: si, copper list: si" "AvailMem con -a 30: entro 30 MB, MEMF_TOTAL oltre: si" \
         "SetPrefs poi GetPrefs: shade 2, densita' 3" "GetDefPrefs: shade 0" "CMD_WRITE: 0" \
         "solo misure: 1200 x 600 punti" "PRD_DUMPRPORT: 0" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    vista: $e"; else echo "FAIL  vista: expected \"$e\""; echo "$out"; status=1; fi
done
# Extra Halfbrite (colours 32-63: the first 32 at half brightness) and HAM screens
SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/snap" AMI68X_EVENTS="900:snap:ehb;3000:snap:ham" timeout 30 "$A" mezzetinte >/dev/null 2>&1
for e in "ehb 10,50=EE8800 30,50=774400 50,50=224466 70,50=112233" \
         "ham 5,50=112233 10,50=11FF33 20,50=11FF00 30,50=88FF00 40,50=EE0000 60,50=112233"; do
    set -- $e; n=$1; shift
    got=$(python3 -I "$R/tests/bmppix.py" "$W/snap/$n.bmp" "$@" 2>&1)
    if [ "$got" = ok ]; then echo "ok    mezzetinte: $n"; else echo "FAIL  mezzetinte: $n: $got"; status=1; fi
done
cp vista dpaint                    # Deluxe Paint by its name: 30 MB without -a, any other program all of it
for p in dpaint vista; do
    want=$([ $p = dpaint ] && echo "entro 30 MB" || echo oltre)
    got=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_PRINTDIR="$W/stampe2" timeout 30 "$A" $p 2>/dev/null | grep "^AvailMem")
    case "$got" in "AvailMem con -a 30: $want, "*) echo "ok    $p senza -a: AvailMem $want" ;; *) echo "FAIL  $p senza -a: $got"; status=1 ;; esac
done
if [ "$(cat "$W/stampe/ami68x-print.txt" 2>/dev/null)" = "$(printf 'Ciao stampante\ngrassetto')" ]; then echo "ok    vista: testo stampato senza i comandi ESC"
else echo "FAIL  vista: testo stampato"; cat "$W/stampe/ami68x-print.txt"; status=1; fi
if python3 -c "import PIL" 2>/dev/null; then
    python3 - "$W/snap" "$W/stampe" <<'PY' || status=1
import sys
from PIL import Image
d, p = sys.argv[1], sys.argv[2]
px = lambda f, x, y: "%02x%02x%02x" % Image.open(f).convert("RGB").getpixel((x, y))
tests = [("LoadView: la BitMap della View", px(d + "/v1.bmp", 100, 100) == "0000ff"),
         ("LoadView(ActiView): di nuovo lo schermo", px(d + "/v2.bmp", 100, 100) == "ff0000"),
         ("PRD_DUMPRPORT: PNG 40x20 verde", Image.open(p + "/ami68x-print-001.png").size == (40, 20) and px(p + "/ami68x-print-001.png", 5, 5) == "00ff00")]
bad = 0
for name, ok in tests:
    print(("ok    vista: " if ok else "FAIL  vista: ") + name)
    bad |= not ok
sys.exit(bad)
PY
fi

# a CON: console window: formatted output, an edited line, status reports, RAW mode
EV8="300:key:Amiga;350:key:bs;360:key:a;400:key:return;600:key:up;650:key:x"
for e in "AUTO senza I/O: nessuna finestra da chiudere" "interattiva: si" "letto (6): Amiga" "finestra: 13 righe, 47 colonne" "cursore: riga 5 colonna 10" \
         "tasti raw: 9b 41 78" "WaitForChar senza input: no" "fine"; do
    check console "$e" "$EV8"
done

# RTG: cybergraphics.library on a 24-bit screen; the window is dragged and
# its truecolor contents move with it
EV8="300:snap:r1;400:down:@150:35;450:move:@250:135;500:up:@250:135;600:snap:r2;700:close"
for e in "modo migliore: RTG 640x480 24 bit" "modi da 15 bit in su: 12, il primo AMI68X: 320x240x16" \
         "schermo 640x480, bitmap 24 bit, cybergfx 1, formato 11" "sfumatura in (200,50): c800c8" \
         "riempimento arancio: ff8000" "pixel scritto: 123456" "invertito: 007fff" "penna 5: 20c040" \
         "bitmap: 24 bit, lineare 1" "lock: si, formato 11, 256 byte per riga, larga 64" "dalla bitmap: 0080bf" \
         "schermo bloccato: ffff00" "monitor PAL: pal.monitor, 50 Hz, 15 kHz" "PAL:HighRes per il Workbench: si" \
         "OpenMonitor del modo RTG: rtg.monitor" "fine"; do
    check rtg "$e" "$EV8"
done
SDL_VIDEODRIVER=dummy AMI68X_SNAPDIR="$W/snap" AMI68X_EVENTS="$EV8" timeout 30 "$A" rtg >/dev/null 2>&1
if python3 -c "import PIL" 2>/dev/null; then
    python3 - "$W/snap" <<'PY' || status=1
import sys
from PIL import Image
d = sys.argv[1]
px = lambda n, x, y: "%02x%02x%02x" % Image.open("%s/%s.bmp" % (d, n)).convert("RGB").getpixel((x, y))
tests = [("sfumatura a 24 bit sullo schermo", px("r1", 234, 96) == "c800c8"),
         ("bitmap chunky copiata nella finestra", px("r1", 66, 172) == "0080bf"),
         ("schermo bloccato scritto nella finestra", px("r1", 150, 180) == "ffff00"),
         ("finestra trascinata: la sfumatura la segue", px("r2", 334, 196) == "c800c8"),
         ("finestra trascinata: il giallo la segue", px("r2", 250, 280) == "ffff00" and px("r2", 60, 60) == "aaaaaa")]
bad = 0
for name, ok in tests:
    print("%s rtg: %s" % ("ok   " if ok else "FAIL ", name))
    bad += not ok
sys.exit(1 if bad else 0)
PY
fi

# task priorities: the high one first, preemption on Signal()
out=$(timeout 30 "$A" priorita 2>/dev/null)
for e in "ordine di fine: alta poi bassa" "giri di bassa quando alta ha finito: 0" \
         "task a priorita' 10 svegliato subito: si" "SetTaskPri restituisce la vecchia: 0" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    priorita: $e"; else echo "FAIL  priorita: expected \"$e\""; echo "$out"; status=1; fi
done
# AmigaDOS handlers loaded from disk: MEMO: mounted with -M (the handler
# itself), MEM2: by the Mount command from a DOSDrivers entry
mkdir -p devs/DOSDrivers && cp memoria devs/DOSDrivers/
printf '/* un secondo disco in memoria */\nHandler   = memoria\nStack     = 8000\nPriority  = 5\nGlobVec   = -1\nStartup   = "Secondo"\n' > devs/DOSDrivers/MEM2
out=$(timeout 30 "$A" -A DEVS="$W/devs" -M MEMO=memoria gestore 2>/dev/null)
for e in "aperto MEMO:saluti.txt: si, interattivo: no" "FGets: ciao dal disco in memoria" "posizione dopo FGets: 26" \
         "Read dalla fine: 11 \"terza riga\"" "ExamineFH: saluti.txt 50 byte" "NameFromFH: MemDisk:saluti.txt" \
         "DeviceProc e' il porto del file: si" "DoPkt ACTION_IS_FILESYSTEM: -1" "NameFromLock: MemDisk:cartella" \
         "  e' MemDisk:saluti.txt" "ParentDir: MemDisk:, SameLock con la radice: 1" "Rename: si" \
         "DeleteFile protetto: no, IoErr 222" "Examine: nota.txt commento \"un commento\" 8 byte" "OpenFromLock: \"relativa\"" \
         "MEMO: e' \"MemDisk\" (tipo 1): nota.txt(8) cartella/(0) saluti.txt(50) -> 3 voci, fine: si" \
         "DeleteFile cartella: si" "non trovato: no, IoErr 205" "MemDisk: e' \"MemDisk\" (tipo 1): nota.txt(8) saluti.txt(50) -> 2 voci" \
         "volume MemDisk nella DosList: si" "device MEMO nella DosList: si, dn_Task: si" "Info: 2048 blocchi da 512, usati 5" \
         "ExAll: nota.txt 8 \"un commento\"" "ExAll: 2 voci" "Mount MEM2: 0" "Secondo: e' \"Secondo\" (tipo 1): x(7) -> 1 voci" \
         "Mount ripetuto: 20" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    gestore: $e"; else echo "FAIL  gestore: expected \"$e\""; echo "$out"; status=1; fi
done
# real handlers from Aminet (util/misc/NOP-Handler, util/cli/random-handler)
NOPH="$OLDPWD/tests/aminet/nophandler/NOP-Handler"
RNDH="$OLDPWD/tests/aminet/randomhandler/Random-Handler"
if [ -d "$NOPH" ] && [ -d "$RNDH" ]; then
    mkdir -p L && cp "$NOPH/L/NOP-Handler" L/ && cp "$RNDH/Handler/random-handler" L/Random-Handler
    hcheck() {   # mount, file, bytes, expected line
        out=$(timeout 30 "$A" -A L="$W/L" -M "$1" leggi "$2" "$3" 2>/dev/null)
        if echo "$out" | grep -qF "$4"; then echo "ok    handler $2: $4"; else echo "FAIL  handler $2: expected \"$4\""; echo "$out"; status=1; fi
    }
    hcheck NOP="$NOPH/Devs/DOSDrivers/NOP" NOP:1K 100000 "letti 1024 byte, ultimo Read 0"
    hcheck NOP="$NOPH/Devs/DOSDrivers/NOP" NOP: 300000 "letti 300000 byte"
    hcheck NOP="$NOPH/Devs/DOSDrivers/NOP" NOP:1K 100000 "Write: 3"
    hcheck RANDOM="$RNDH/Handler/RANDOM" RANDOM:r9s1234 100000 "primi byte: 13 ec 9b 7b 95 55 e8 c0"
    hcheck RANDOM="$RNDH/Handler/RANDOM" RANDOM:r5 100000 "letti 100000 byte"
else
    echo "skip: handler da Aminet (needs tests/aminet/nophandler and tests/aminet/randomhandler)"
fi
# colorwheel.gadget and gradientslider.gadget: libraries, conversions,
# attributes, the slider as the wheel's brightness, clicks and a drag
EV9="500:click:203:69;700:click:110:25;900:click:110:70;1100:down:240:24;1200:move:240:50;1300:move:240:69;1400:up:240:69;1800:close"
for e in "librerie: colorwheel gradientslider" "HSB rosso -> RGB ffffffff 00000000 00000000" \
         "RGB verde -> tinta 55 saturazione ff luminosita' ff" "la classe della libreria e' quella dell'oggetto: si" \
         "blu: tinta aa saturazione ff" "cursore a c000 -> luminosita' 3fff3fff" "luminosita' piena -> cursore 0000" \
         "ruota: tinta 00 saturazione fa" "ruota: tinta 3f saturazione fa" "ruota: tinta d2 saturazione 03" \
         "cursore: 8000, luminosita' 7fff7fff" "aggiornamenti dalla ruota: si" "fine"; do
    check ruota "$e" "$EV9"
done

# DOS packets sent to a filehandle's handler port (as asyncio.library does)
out=$(timeout 30 "$A" pacchetti 2>/dev/null)
for e in 'ACTION_READ: 5 byte "Amiga"' "ACTION_SEEK: posizione precedente 5" 'dopo il seek: "pacchetti"' \
         "filesystem: si" "azione sconosciuta: 0, IoErr 209"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    pacchetti: $e"; else echo "FAIL  pacchetti: expected \"$e\""; echo "$out"; status=1; fi
done

# sound: one run each, the mixer output captured as WAV and analysed
# (dominant frequency of each 50 ms on the left and right channels)
outcheck() {   # name, output, expected line
    if echo "$2" | grep -qF "$3"; then echo "ok    $1: $3"; else echo "FAIL  $1: expected \"$3\""; echo "$2"; status=1; fi
}
wavcheck() {   # name, wav, expected (left,right) segments in order
    python3 - "$@" <<'PY' || status=1
import sys, wave
import numpy as np
name, path, exp = sys.argv[1], sys.argv[2], [tuple(e.split(",")) for e in sys.argv[3:]]
w = wave.open(path); r = w.getframerate()
a = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).astype(float)
win = r // 20
def dom(x):
    if np.sqrt((x ** 2).mean()) < 300: return None
    f = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    return np.fft.rfftfreq(len(x), 1 / r)[f.argmax()]
seq = [(dom(a[i:i + win, 0]), dom(a[i:i + win, 1])) for i in range(0, len(a) - win, win)]
def match(got, want):
    return all((g is None) if v == "-" else (g is not None and abs(g - float(v)) <= 25) for g, v in zip(got, want))
k = 0
for got in seq:
    if k < len(exp) and match(got, exp[k]) and sum(match(g, exp[k]) for g in seq) >= 2: k += 1
ok = k == len(exp)
print("%s %s: suono nel WAV %s" % ("ok   " if ok else "FAIL ", name, " ".join("/".join(e) for e in exp)))
sys.exit(0 if ok else 1)
PY
}
out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO_WAV="$W/suono.wav" timeout 30 "$A" suono 2>/dev/null)
for e in "audio.device: errore 0, canali 1" "scrittura sincrona: errore 0" "secondo canale: errore 0, canali 2" \
         "in corso: si" "due canali: errori 0 0" "waitcycle: errore 0" "scrittura infinita interrotta: errore -2" \
         "ahi.device: errore 0" "prima finita, seconda in corso: si" "ahi collegate: errori 0 0, attuali 8820" \
         "modo AHI: ami68x: host audio, stereo, 16 bit, 16 bit" "AllocAudio ok, LoadSound 0" \
         "hook del suono: molti, tick del player: al passo" "fine"; do
    outcheck suono "$out" "$e"
done
wavcheck suono "$W/suono.wav" 440,- 440,880 220,- 1000,1000 660,660

# iffparse.library and datatypes: media made with PIL; the window is checked through ReadRGBPixel
if python3 -c "import PIL" 2>/dev/null; then
    mkdir -p media
    python3 - media <<'PY'
import sys, wave, struct, math
from PIL import Image
d = sys.argv[1] + "/"
im = Image.new("RGB", (48, 32))
for y in range(32):
    for x in range(48): im.putpixel((x, y), (x * 5, y * 8, 200))
im.save(d + "prova.png"); im.save(d + "prova.bmp")
g = Image.new("P", (48, 32)); g.putpalette([0, 0, 0, 255, 128, 0, 0, 128, 255] + [0] * 759)
for y in range(32):
    for x in range(48): g.putpixel((x, y), 1 if x < 24 else 2)
g.save(d + "prova.gif")
w = wave.open(d + "prova.wav", "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
w.writeframes(b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 550 * i / 22050))) for i in range(11025)))
w.close()
open(d + "prova.txt", "wb").write("Caff\u00e8\tok\r\nseconda riga\n\nquarta".encode("utf-8"))
open(d + "prova.guide", "wb").write(b'@database prova\n@index altro\n@node main "Prova"\n@{b}Titolo@{ub}\n@{" Altro " link altro} e \\@ testo\n@endnode\n@node altro "Altro"\nriga\n@endnode\n')
PY
    out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO_WAV="$W/dt.wav" AMI68X_EVENTS="1300:close" timeout 30 "$A" datatipi 2>/dev/null)
    for e in "ParseIFF 0, BMHD 64x32 profondita' 3, CMAP 24 byte" "fermo su BODY, 768 byte; prima riga: 24 byte letti, ff ff ff" \
             "passo passo: FORM BMHD CMAP BODY (fine -1)" "barre.ilbm: ILBM, 64x32, 3 bit, 8 colori, pixel (5,5) 000000" \
             "prova.png: PNG, 48x32, 24 bit, 256 colori, pixel (5,5) 1928c8" "prova.gif: GIF, 48x32, 2 bit, 4 colori, pixel (5,5) ff8000" \
             "prova.bmp: BMP, 48x32, 24 bit, 256 colori, pixel (5,5) 1928c8" "png come suono: rifiutato (IoErr 212)" \
             "finestra: barre in (35,25) ffff00, png in (95,25) 1928c8, gif in (155,25) ff8000" \
             "8svx: 8000 campioni, periodo 443" "wav: 11025 campioni, periodo 160, 16 bit" "suono finito: si" \
             "testo: ascii, gruppo text, 30 byte, 4 righe, 12 colonne, quinto carattere e8" \
             "guida: AmigaGuide, 2 righe di main, alte 10" "fine"; do
        outcheck datatipi "$out" "$e"
    done
    wavcheck datatipi "$W/dt.wav" 400,400 550,550
else
    echo "skip: datatipi (needs Python PIL)"
fi

# MUI 3.8 from Aminet (util/libs/mui38usr), if extracted: every demo opens, draws and closes
MUI="$OLDPWD/tests/aminet/mui38usr/MUI"
if [ -d "$MUI/Demos" ] && python3 -c "import PIL" 2>/dev/null; then
    mkdir -p muienv muit muiram muisnap
    printf 'ciao\n' > muiram/leggimi.txt
    for d in MUI-Demo ShowHide Pages Slidorama Layout Popup Balancing Virtual Menus DragnDrop Class1 Class2 Class3 \
             EnvBrowser Subtask InputHandler AppWindow; do
        SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/muisnap" AMI68X_EVENTS="2500:snap:$d;3000:close;3500:close" \
            timeout 30 "$A" -A MUI="$MUI" -A LIBS="$MUI/Libs" -A ENV="$W/muienv" -A T="$W/muit" -A RAM="$W/muiram" \
            "$MUI/Demos/$d" >/dev/null 2>&1; r=$?
        # inside the frame, at least 2% of the pixels differ from the background: real contents
        n=$(python3 -c "
from PIL import Image; import sys
im = Image.open(sys.argv[1]).convert('RGB'); w, h = im.size
px = [im.getpixel((x, y)) for y in range(14, h - 4) for x in range(6, w - 22)]
bg = max(set(px), key=px.count)
print(100 * sum(p != bg for p in px) // max(len(px), 1))" "$W/muisnap/$d.bmp" 2>/dev/null)
        if [ $r = 0 ] && [ "${n:-0}" -ge 2 ]; then echo "ok    mui: $d (contenuto $n%)"; else echo "FAIL  mui: $d exit $r, contenuto ${n:-0}%"; status=1; fi
    done
    # MUI-Demo: the Listviews window lists RAM: and the assigns
    SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/muisnap" AMI68X_EVENTS="3000:click:135:155;5000:snap:lv;5500:close;6500:close" \
        timeout 30 "$A" -A MUI="$MUI" -A LIBS="$MUI/Libs" -A ENV="$W/muienv" -A T="$W/muit" -A RAM="$W/muiram" "$MUI/Demos/MUI-Demo" >/dev/null 2>&1
    if [ -f "$W/muisnap/lv.bmp" ]; then echo "ok    mui: MUI-Demo apre la finestra Listviews"; else echo "FAIL  mui: niente finestra Listviews"; status=1; fi
    # the preferences: a click on the image below the list (ParseIX wrote past its IX: a Guru)
    SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="2500:click:18:134;4000:close;4500:close;5000:close" \
        timeout 30 "$A" -A MUI="$MUI" -A LIBS="$MUI/Libs" -A ENV="$W/muienv" -A T="$W/muit" -A RAM="$W/muiram" "$MUI/MUI" >/dev/null 2>&1; r=$?
    if [ $r = 0 ]; then echo "ok    mui: preferenze, clic sull'immagine"; else echo "FAIL  mui: preferenze, clic sull'immagine: exit $r"; status=1; fi
    # BoopsiDoor: a colorwheel.gadget inside MUI; a click on it moves the Hue and Saturation gauges
    SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/muisnap" AMI68X_EVENTS="2000:snap:bd0;2300:click:30:75;2800:snap:bd1;3000:close;3500:close" \
        timeout 30 "$A" -A MUI="$MUI" -A LIBS="$MUI/Libs" -A ENV="$W/muienv" -A T="$W/muit" -A RAM="$W/muiram" "$MUI/Demos/BoopsiDoor" >/dev/null 2>&1
    n=$(python3 -c "
from PIL import Image; import sys
a = Image.open(sys.argv[1]).convert('RGB'); b = Image.open(sys.argv[2]).convert('RGB')
print(sum(a.getpixel((x, y)) != b.getpixel((x, y)) for x in range(100, 160) for y in range(12, 32)))" "$W/muisnap/bd0.bmp" "$W/muisnap/bd1.bmp" 2>/dev/null)
    if [ "${n:-0}" -ge 40 ]; then echo "ok    mui: BoopsiDoor, la ruota muove gli indicatori"; else echo "FAIL  mui: BoopsiDoor (${n:-0} pixel cambiati)"; status=1; fi
else
    echo "skip: mui (needs tests/aminet/mui38usr and Python PIL)"
fi

# ReqTools 2.x from Aminet (util/libs/ReqToolsUsr), if extracted: the demo's
# requesters draw their backdrop pattern under the buttons, the file
# requester lists the drawer and the palette requester opens
RT="$OLDPWD/tests/aminet/reqtools/ReqTools"
if [ -f "$RT/Demo/demo" ] && python3 -c "import PIL" 2>/dev/null; then
    mkdir -p rtsnap
    ev="1000:snap:rt1;"; t=1000
    for i in $(seq 1 36); do ev="$ev$((t+200)):key:return;"; t=$((t+600)); [ $i = 25 ] && ev="$ev$((t+300)):snap:rtfile;"; done
    (cd "$RT/Demo" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/rtsnap" AMI68X_EVENTS="$ev$((t+800)):snap:rtpal;$((t+1200)):quit" \
        timeout 60 "$A" -A LIBS="$RT/libs" ./demo >/dev/null 2>&1)
    res=$(python3 -c "
import sys
from PIL import Image
d = sys.argv[1]
a = Image.open(d + '/rt1.bmp').convert('RGB')
pat = len(set(a.getpixel((x, 75)) for x in range(5, 12)))          # backdrop: two pens alternating
btn = sum(a.getpixel((x, y)) == (0, 0, 0) for x in range(105, 230) for y in range(68, 78))   # the button's text
f = Image.open(d + '/rtfile.bmp').convert('RGB')
lst = sum(f.getpixel((x, y)) == (0, 0, 0) for x in range(12, 60) for y in range(12, 20))      # 'demo' listed
p = Image.open(d + '/rtpal.bmp')
print(a.size == (334, 84) and pat == 2 and btn > 30, f.size == (330, 282) and lst > 10, p.size == (256, 116))
" "$W/rtsnap" 2>/dev/null)
    set -- $res
    if [ "$1" = True ]; then echo "ok    reqtools: requester con sfondo a trama e pulsante"; else echo "FAIL  reqtools: requester ($res)"; status=1; fi
    if [ "$2" = True ]; then echo "ok    reqtools: il file requester elenca il cassetto"; else echo "FAIL  reqtools: file requester ($res)"; status=1; fi
    if [ "$3" = True ]; then echo "ok    reqtools: palette requester aperto"; else echo "FAIL  reqtools: palette requester ($res)"; status=1; fi
    # the preferences editor saves "Fancy color wheel" (a binary ENV variable);
    # then the palette requester holds a colorwheel.gadget and a gradientslider.gadget
    mkdir -p rtenv
    (cd "$RT/Prefs" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="1500:click:100:70;2000:click:100:70;3000:click:55:167" \
        timeout 30 "$A" -A LIBS="$RT/libs" -A ENV="$W/rtenv" -A ENVARC="$W/rtenv" ./ReqTools >/dev/null 2>&1)
    ev=""; t=1000
    for i in $(seq 1 36); do ev="$ev$((t+200)):key:return;"; t=$((t+600)); done
    (cd "$RT/Demo" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_SNAPDIR="$W/rtsnap" AMI68X_EVENTS="$ev$((t+800)):snap:rtwheel;$((t+1200)):quit" \
        timeout 60 "$A" -A LIBS="$RT/libs" -A ENV="$W/rtenv" ./demo >/dev/null 2>&1)
    sz=$(python3 -c "import sys; from PIL import Image; print('%dx%d' % Image.open(sys.argv[1]).size)" "$W/rtsnap/rtwheel.bmp" 2>/dev/null)
    if [ -s "$W/rtenv/ReqTools.prefs" ] && [ "$sz" = 331x116 ]; then echo "ok    reqtools: palette requester con la ruota dei colori"
    else echo "FAIL  reqtools: palette con la ruota ($sz)"; status=1; fi
else
    echo "skip: reqtools (needs tests/aminet/reqtools and Python PIL)"
fi

# the JIT drops condition codes its successor overwrites: patching that
# successor must retranslate the block (exit code 0; 255 = stale flags)
"$A" "$V/bin/vasmm68k_mot" -quiet -no-opt -Fhunkexe -nosym -o smcflag smcflag.s >/dev/null
for m in "" "-i"; do
    "$A" $m smcflag; r=$?
    if [ $r = 0 ]; then echo "ok    smcflag ${m:-JIT}: codice automodificante e flag"; else echo "FAIL  smcflag ${m:-JIT}: exit $r"; status=1; fi
done

# Kickstart 1.x programs (ABasiC): a second HUNK_END in the file, AmigaDOS's
# BCPL routines at -28 in dos.library, CON: on the program's own window
"$A" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o bcplcon bcplcon.s >/dev/null &&
    python3 -I "$OLDPWD/tests/hunkend2.py" bcplcon || { echo "FAIL  bcplcon: build"; status=1; }
for m in "" "-i"; do
    out=$(SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_EVENTS="600:key:x" timeout 30 "$A" $m bcplcon 2>&1); r=$?
    if [ $r = 0 ] && [ "$out" = "$(printf 'console: ok\nletto: x\nfine')" ]; then
        echo "ok    bcplcon ${m:-JIT}: HUNK_END doppio, BCPL a -28, CON: sulla finestra del programma"
    else echo "FAIL  bcplcon ${m:-JIT}: exit $r"; echo "$out"; status=1; fi
done

# disk images: an ADF made by tools/mkadf.py, served by ami68x's own OFS/FFS
# handler; then a program started from the disk itself
MK="$OLDPWD/tools/mkadf.py"
printf 'Questo e'"'"' un dischetto di prova.\nseconda riga\n' > leggimi
for fs in "" "--ofs"; do
    python3 "$MK" prova.adf -n Prova $fs eco=Dir1/eco leggimi >/dev/null || { echo "FAIL: mkadf $fs"; status=1; continue; }
    out=$(timeout 60 "$A" -M DF0=prova.adf disco 2>&1)
    for e in "Prova: blocchi 1758 usati 22" "Prova:Dir1 e' \"Dir1\" (tipo 2): eco(" "prima riga di leggimi: Questo e' un dischetto di prova." \
             "lunghezza di leggimi: 46" "nuovo.txt: scritti 3000, riletti 3000, uguali: si" "grande: scritti 200000, riletti 200000, uguali: si" \
             "blocchi in piu': si" "in coda: Write 4, lunghezza 3004" "dopo SetFileSize: 100 byte" "CreateDir: si" "Rename: si" \
             "Delete di una cartella piena: 0, errore 216" "Rename in se stessa: 0" "spostato.txt: 100 byte, commento \"un commento\", protezione 1" \
             "NameFromLock: Prova:Cartella/spostato.txt" "Delete di un file in uso: 0, errore 202" "Delete di un file protetto: 0, errore 222" \
             "Delete: -1" "Lock senza maiuscole: si" "Delete della cartella vuota: -1" "Dir1: 101 voci, F57: file 57" \
             "disco pieno: 400000 -221" "enorme: 400000 byte, uguale: si"; do
        if echo "$out" | grep -qF "$e"; then echo "ok    disco ${fs:---ffs}: $e"; else echo "FAIL  disco ${fs:---ffs}: expected \"$e\""; echo "$out"; status=1; fi
    done
    if command -v xdftool >/dev/null 2>&1; then
        if xdftool prova.adf fsck 2>&1 | grep -q "Filesystem is clean"; then echo "ok    disco ${fs:---ffs}: xdftool lo trova integro"
        else echo "FAIL  disco ${fs:---ffs}: xdftool fsck"; status=1; fi
    fi
done
python3 "$MK" programmi.adf -n Programmi eco=c/eco sudisco=c/sudisco libs/prova.library=libs/prova.library leggimi >/dev/null
python3 "$MK" secondo.adf -n Secondo leggimi=altro >/dev/null
out=$(timeout 60 "$A" -M DF0=programmi.adf -M DF1=secondo.adf DF0:c/sudisco 2>&1)
for e in "PROGDIR: Programmi:c" "PROGDIR:/leggimi: Questo e' un dischetto di prova." "eco: dal disco" "SystemTags DF0:c/eco: 0" \
         "eco: nella cartella corrente" "dalla cartella corrente: 0" "eco: da C:" "da C:: 0" "prova.library dal disco: si" \
         "SPOSTA: sul secondo disco: Questo e' un dischetto di prova." "SPOSTA: su T:: altro non c'e', assegnato si" "SPOSTA: tolto: si" \
         "versione 2.1" "PutDiskObject sul disco: -1, riletta: si, tipo 3"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    sudisco: $e"; else echo "FAIL  sudisco: expected \"$e\""; echo "$out"; status=1; fi
done

# started from a disk: the other ADF/HDF files next to it are in drives too
# (an NDOS image and a second disk with the same name are left out; -n: none)
mkdir -p auto        # (no cd here: the font tests below find tools/ through $OLDPWD)
python3 "$MK" auto/Avvio.adf -n Avvio volumi=c/volumi >/dev/null
python3 "$MK" auto/Giochi.adf -n Giochi leggimi >/dev/null
python3 "$MK" auto/Lavoro.hdf -n Lavoro --size 2097152 leggimi >/dev/null
python3 "$MK" auto/Zcopia.adf -n Giochi >/dev/null
head -c 901120 /dev/zero > auto/Vuoto.adf
out=$(cd auto && timeout 60 "$A" -M DF0=Avvio.adf DF0:c/volumi 2>&1)
for e in "volume: Avvio" "volume: Giochi" "volume: Lavoro" "DF0: contiene Avvio:" "DF1: contiene Giochi:" "DF2: vuoto" \
         "DH0: contiene Lavoro:" "Giochi:leggimi: Questo e' un dischetto di prova." "dl_Root: gli stessi volumi" "fine"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    volumi: $e"; else echo "FAIL  volumi: expected \"$e\""; echo "$out"; status=1; fi
done
if echo "$out" | grep -q "senza gestore"; then echo "FAIL  volumi: un volume senza gestore"; echo "$out"; status=1; else echo "ok    volumi: ogni volume ha il suo gestore"; fi
out=$(cd auto && timeout 60 "$A" -n -M DF0=Avvio.adf DF0:c/volumi 2>&1)
if echo "$out" | grep -qF "DF1: vuoto" && ! echo "$out" | grep -qF "volume: Giochi"; then echo "ok    volumi -n: nessun disco in piu'"
else echo "FAIL  volumi -n"; echo "$out"; status=1; fi

# two disks started together: a RAM: each, and the second does not empty the
# first's; a third start, once they have ended, takes the first's again, empty
mkdir -p due/tmp
echo "SYS:ramdue" > due/avvio
for n in primo secondo terzo; do
    echo $n > due/nome
    python3 "$MK" due/$n.hdf -n $n --size 2097152 ramdue due/avvio=S/Startup-Sequence due/nome=nome >/dev/null || { echo "FAIL: mkadf $n"; status=1; }
done
(cd due && TMPDIR="$W/due/tmp" timeout 40 "$A" -n -M DH0=primo.hdf DH0: > primo.txt 2>&1) &
for i in $(seq 1 100); do [ -s due/pronto ] && break; sleep 0.1; done
(cd due && TMPDIR="$W/due/tmp" timeout 20 "$A" -n -M DH0=secondo.hdf DH0: > secondo.txt 2>&1)
echo via > due/via
wait
(cd due && TMPDIR="$W/due/tmp" timeout 20 "$A" -n -M DH0=terzo.hdf DH0: > terzo.txt 2>&1)
out=$(cat due/primo.txt due/secondo.txt due/terzo.txt; cd due/tmp && ls -d ami68x-ram-*-boot* | grep -v lock | sed 's/ami68x-ram-[0-9]*/cartella/')
for e in "primo: RAM: vuota" "secondo: RAM: vuota" "secondo: ritrovo: secondo" "primo: aspettato: si" "primo: ritrovo: primo" \
         "terzo: RAM: vuota" "cartella-boot-2"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    ramdue: $e"; else echo "FAIL  ramdue: expected \"$e\""; echo "$out"; status=1; fi
done
if echo "$out" | grep -qF "cartella-boot-3"; then echo "FAIL  ramdue: la prima cartella non e' tornata libera"; status=1; else echo "ok    ramdue: la prima cartella torna libera"; fi

# the AmigaDOS 'd' protection bit on a host file: kept beside the file
# (extended attribute or NTFS stream); skipped where the filesystem has none
out=$(timeout 30 "$A" protezione 2>&1)
if echo "$out" | grep -q "^SetProtection:"; then echo "skip  protezione: nessun attributo esteso qui"
else
    for e in "prima: 00000000" "dopo: 00000001" "DeleteFile protetto: 0 222" "tolto: 00000000" "DeleteFile: -1"; do
        if echo "$out" | grep -qF "$e"; then echo "ok    protezione: $e"; else echo "FAIL  protezione: expected \"$e\""; echo "$out"; status=1; fi
    done
fi

# what AmigaOS's own commands need: MatchFirst/MatchNext entering
# directories, hand-compiled patterns, the resident list, -A to a disk
mkdir -p albero/a/b && echo uno > albero/a/uno.txt && echo due > albero/a/b/due.txt && echo x > albero/a/note.doc && echo r > albero/radice
python3 "$MK" comandi.adf -n Prova albero/a=a albero/radice=radice eco=c/eco >/dev/null
out=$(timeout 60 "$A" -M DF0=comandi.adf -A X=DF0:a comandi 2>&1)
for e in "DF0:: DF0:> DF0:a> DF0:a/b> DF0:a/b/due.txt <b DF0:a/note.doc DF0:a/uno.txt <a DF0:c> DF0:c/eco <c DF0:radice <Prova (232)" \
         "DF0:a/#?.txt: DF0:a/uno.txt (232)" "Prova:a/b: Prova:a/b> Prova:a/b/due.txt <b (232)" "token a mano: 1 0" \
         "ParsePatternNoCase: 1 0" "FindSegment: si, uso 0" "eco: dalla lista dei residenti" "Eco residente: 0" \
         "FindSegment di sistema: no" "dopo REMOVE: no" "X: e' Prova:a"; do
    if echo "$out" | grep -qF "$e"; then echo "ok    comandi: $e"; else echo "FAIL  comandi: expected \"$e\""; echo "$out"; status=1; fi
done
# diskfont.library: Amiga fonts made from the X11 "Clean" fonts
X=/usr/share/fonts/X11/misc
if [ -f $X/clR8x13.pcf.gz ] && python3 -c "import PIL" 2>/dev/null; then
    G="$OLDPWD/tools/gen_amigafont.py"
    python3 "$G" fonts clean $X/clR6x10.pcf.gz $X/clR8x13.pcf.gz $X/clR8x16.pcf.gz >/dev/null &&
    python3 "$G" --prop fonts cleanprop $X/clR6x10.pcf.gz $X/clR8x13.pcf.gz >/dev/null &&
    python3 "$G" --prop fonts cleanbold $X/clB8x13.pcf.gz >/dev/null
    fcheck() { out=$(SDL_VIDEODRIVER=dummy AMI68X_EVENTS="300:close" timeout 30 "$A" -A FONTS="$W/fonts" font 2>/dev/null)
        if echo "$out" | grep -qF "$1"; then echo "ok    font: $1"; else echo "FAIL  font: expected \"$1\""; echo "$out"; status=1; fi; }
    for e in "font su disco: 6" "disco: clean.font 16" "disco: cleanprop.font 13" "disco: cleanbold.font 13" \
             "cleanprop: 13 punti, larghezza 8, baseline 10, proporzionale" "clean 12 -> 13 punti, fisso" \
             "OpenFont trova cleanprop in memoria: si" "OpenFont di un font assente: NULL" \
             "TextLength proporzionale \"Amiga illumina\": 98" "TextExtent \"Testo\": 38 x 13, y da -10 a 2" \
             "TextFit in 40 pixel: 5 caratteri (38 pixel)" "TextLength fisso \"Amiga illumina\": 112" \
             "TextLength in grassetto: 40" "fine"; do
        fcheck "$e"
    done
else
    echo "skip: font (needs the X11 Clean fonts and Python PIL)"
fi
rm -rf "$W"
exit $status
