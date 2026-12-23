#!/bin/sh
# WHDLoad Slaves (src/whd_slave.c), through ami68x --whdinfo:
#  1. Slaves built here (tests/whdslaves.py): valid ones of every structure
#     version, and malformed ones that must be refused with the right reason;
#  2. the Slaves of WHDLoad's official DEV package (whdload.de), when it can
#     be downloaded and its SHA-256 is the one checked here (the package keeps
#     its name across versions: a newer one is skipped, not failed);
#  3. ami68x --whdload (M2): WHDLoad's own QA suite from that package
#     (tests/whdqa.py compares every check with the result qa.asm expects),
#     tests/whd/prova.s, a Slave of ours for what the suite leaves out, and
#     tests/whd/cpu.s for the CPU (M4: exceptions, trace, interrupts, STOP),
#     tests/whd/chips.s for the clock (M5: VBL, CIAs, keyboard, Delay),
#     tests/whd/display.s for the picture (M6: copper, bitplanes, sprites),
#     tests/whd/fit.s for the part of the frame shown, and AGA's wide fetches,
#     tests/whd/blitbeam.s for a blit over the picture being shown,
#     tests/whd/blitpaula.s for M7 (the blitter's time, audio DMA, ports),
#     a game's icon (M8: its tool types; from the Workbench and the Shell,
#     with tests/whdicon.py and tests/whd/shellcmd.s),
#     tests/whd/audio.s for Paula's ADKCON, filter and a one-shot sound effect (tests/wavmod.py),
#     tests/whd/protect.s for resload_Protect* (the host's pages as the MMU),
#     tests/whd/patch13.s for the patch list of a Slave made for WHDLoad 13,
#     tests/whd/aga.s for the AGA chips (and display.s again with AGA),
#     tests/whd/kick.s for kickemu, on images made by tests/whdkick.py,
#     tests/whd/delta.s for resload_Delta, on files made by tests/whddelta.py,
#     tests/whd/scan.s for AGA's scan doubling and the sprites in the border,
#     tests/whd/ntsc.s for the PAL and NTSC machines (the NTSC and PAL options),
#     tests/whd/turbo.s for the CPU's speed (Turbo, Turbo=Auto, the game's .ami68x),
#     tests/whd/steady.s for SteadyColors (a sprite colour the game cycles, kept still in the picture),
#     and again for Filter= and Fit= (the options, ~/.ami68x/whdload.prefs; the frame stays the same),
#     tests/whd/vga.s for the 31 kHz modes (productivity),
#     tests/whd/state.s for the saved states: the six slots, Resume=, the slots' panel (AMI68X_WHDUI, on SDL's dummy display),
#     tests/whd/statekick.s for a state of a Slave that calls resload_LoadKick,
#     tests/whd/cd32pad.s for the CD32 pad,
#     built with vasm from Aminet's vbcc (under tests/aminet, like run_gui.sh).
cd "$(dirname "$0")/.."
command -v python3 >/dev/null || { echo "skip: whd (no python3)"; exit 0; }
[ -x ./ami68x ] || { echo "FAIL: ami68x not built"; exit 1; }
status=0
python3 -I tests/whdslaves.py "$PWD/ami68x" || status=1

DEV_URL=https://whdload.de/whdload/WHDLoad_dev.lha
DEV_SHA=f43ca6e5abc228f37d561d3772aa0fa791e900a90a39a0e87b3f78711448d1f4
D=tests/aminet/whdload
mkdir -p "$D"
if [ ! -f "$D/WHDLoad_dev.lha" ]; then
    curl -fsSL -m 120 -o "$D/WHDLoad_dev.lha.part" "$DEV_URL" 2>/dev/null && mv "$D/WHDLoad_dev.lha.part" "$D/WHDLoad_dev.lha"
fi
sha=$( (sha256sum "$D/WHDLoad_dev.lha" 2>/dev/null || shasum -a 256 "$D/WHDLoad_dev.lha" 2>/dev/null) | cut -d' ' -f1)
if [ "$sha" != "$DEV_SHA" ]; then
    echo "skip: whd DEV package (not downloaded, or a newer one: SHA-256 ${sha:-none})"
else
    [ -d "$D/dev/WHDLoad" ] || ./ami68x -X "$D/WHDLoad_dev.lha" "$D/dev" >/dev/null || { echo "FAIL: whd DEV package not extracted"; status=1; }
    S=$D/dev/WHDLoad/Src
    for t in "qa/QA.Slave|Quality Assurance Slave|BaseMem       \$40000|ExpMem        \$10000 (64 KB), required" \
             "qa/QADC.Slave|Quality Assurance Slave - DC|ws_Flags      \$2002 (NoError Examine)" \
             "slave-examples/readjoyport.slave|Test ReadJoyPort Slave|keyexit       \$59 (F10)"; do
        f=${t%%|*}; rest=${t#*|}
        out=$(AMI68X_LANG=en ./ami68x --whdinfo "$S/$f" 2>&1); rc=$?
        ok=1; [ $rc = 0 ] || ok=0
        IFS='|'; for want in $rest; do case "$out" in *"$want"*) ;; *) ok=0 ;; esac; done; unset IFS
        if [ $ok = 1 ]; then echo "ok   whd DEV $f"; else echo "FAIL whd DEV $f (exit $rc)"; echo "$out"; status=1; fi
    done
    python3 -I tests/whdqa.py "$PWD/ami68x" "$S/qa" || status=1
fi

V=$PWD/tests/aminet/vbcc_bin_amigaos68k/vbcc_bin_amigaos68k
if [ ! -f "$V/bin/vasmm68k_mot" ]; then
    echo "skip: whd prova.s (vasm from vbcc_bin_amigaos68k missing, see tests/run_gui.sh)"
else
    W=$(mktemp -d)
    cp tests/whd/prova.s "$W"/
    mkdir -p "$W/data/sub/dir"
    printf 'ciao\n' > "$W/data/sub/a.txt"; printf 'x' > "$W/data/sub/B.txt"
    python3 -I -c "import sys; sys.stdout.buffer.write(bytes(i & 255 for i in range(1024)))" > "$W/data/disk.1"
    # TPWM: 7 literals, then 16 matches at distance 7; a flag byte (MSB first) before each 8 items
    python3 -I -c "
import struct, sys
items = [(0, bytes([b])) for b in b'Amiga! ']
left = 280 - 7
while left:
    c = min(18, left); left -= c
    items.append((1, bytes([c - 3, 7])))
out = b'TPWM' + struct.pack('>I', 280)
for g in range(0, len(items), 8):
    grp = items[g:g + 8]
    out += bytes([sum(f << (7 - i) for i, (f, _) in enumerate(grp))]) + b''.join(d for _, d in grp)
sys.stdout.buffer.write(out)" > "$W/data/pack.tpwm"
    # RNC1 (new format) whose packed-data CRC is wrong
    python3 -I -c "import sys; sys.stdout.buffer.write(b'RNC\x01' + (100).to_bytes(4, 'big') + (4).to_bytes(4, 'big') + bytes(6) + b'\x01\x02\x03\x04')" > "$W/data/bad.rnc"
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o prova.slave prova.s >/dev/null); then
        echo "FAIL whd prova.s: vasm"; status=1
    else
        out=$(cd "$W" && AMI68X_LANG=en "$OLDPWD/ami68x" --whdload prova.slave Data=data Custom2=77 FileLog 2>&1); rc=$?
        if [ $rc = 0 ] && grep -q "^Log ok 7$" "$W/.whdl_log" 2>/dev/null; then echo "ok   whd prova.s (resload under --whdload)"
        else echo "FAIL whd prova.s (exit $rc)"; echo "$out"; status=1; fi
        # without Custom2=77 the Slave must notice it and stop with TDREASON_FAILMSG
        out=$(cd "$W" && AMI68X_LANG=en "$OLDPWD/ami68x" --whdload prova.slave Data=data 2>&1); rc=$?
        case "$rc:$out" in 143:*"FAILMSG: resload_Control"*) echo "ok   whd prova.s (a failed check is reported)" ;;
            *) echo "FAIL whd prova.s without Custom2 (exit $rc)"; echo "$out"; status=1 ;; esac
        # damaged packed data: WHDLoad stops the program (TDREASON_DECRUNCH = 30)
        out=$(cd "$W" && AMI68X_LANG=en "$OLDPWD/ami68x" --whdload prova.slave Data=data Custom2=77 Custom3=1 2>&1); rc=$?
        case "$rc:$out" in 130:*"RNC1: damaged packed data"*) echo "ok   whd prova.s (damaged packed data stops it)" ;;
            *) echo "FAIL whd prova.s with bad.rnc (exit $rc)"; echo "$out"; status=1 ;; esac
    fi
    # M4: cpu.s, exceptions, frames, trace, interrupt, STOP; and the cases that must stop it
    cp tests/whd/cpu.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o cpu.slave cpu.s >/dev/null); then
        echo "FAIL whd cpu.s: vasm"; status=1
    else
        for t in "0||0|" \
                 "1||103|exception \"Line-F Emulator\" (vector 11)" \
                 "2||124|Long Read from \$00F80000" \
                 "3||103|exception \"Level 1 Interrupt\" (vector 25)" \
                 "4||20|no interrupt can come" \
                 "5|NoVBRMove|0|" \
                 "6||124|Word Write to \$00010100"; do
            n=${t%%|*}; r=${t#*|}; opt=${r%%|*}; r=${r#*|}; want=${r%%|*}; pat=${r#*|}
            out=$(cd "$W" && AMI68X_LANG=en "$OLDPWD/ami68x" --whdload cpu.slave Custom1=$n $opt 2>&1); rc=$?
            case "$out" in *"$pat"*) ok=1 ;; *) ok=0 ;; esac
            if [ $rc = "$want" ] && [ $ok = 1 ]; then echo "ok   whd cpu.s Custom1=$n $opt (exit $rc)"
            else echo "FAIL whd cpu.s Custom1=$n $opt (exit $rc, expected $want \"$pat\")"; echo "$out"; status=1; fi
        done
    fi
    # M5: chips.s, the clock, VBL, CIAs, keyboard, Delay, ReadJoyPort; quit and debug keys
    cp tests/whd/chips.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o chips.slave chips.s >/dev/null); then
        echo "FAIL whd chips.s: vasm"; status=1
    else
        for t in "0|15:45,16:c5||0|" \
                 "1|8:59||0|" \
                 "1|8:59,9:d9,10:45|QuitKey=\$45|0|" \
                 "2|15:45,16:c5||131|RESLOADTWICE: resload_CRC16" \
                 "3|8:5f||105|quit with debug"; do
            n=${t%%|*}; r=${t#*|}; keys=${r%%|*}; r=${r#*|}; opt=${r%%|*}; r=${r#*|}; want=${r%%|*}; pat=${r#*|}
            out=$(cd "$W" && AMI68X_WHDKEYS=$keys AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload chips.slave Custom1=$n $opt 2>&1); rc=$?
            case "$out" in *"$pat"*) ok=1 ;; *) ok=0 ;; esac
            if [ $rc = "$want" ] && [ $ok = 1 ]; then echo "ok   whd chips.s Custom1=$n keys $keys $opt (exit $rc)"
            else echo "FAIL whd chips.s Custom1=$n keys $keys $opt (exit $rc, expected $want \"$pat\")"; echo "$out"; status=1; fi
        done
    fi
    # M6: display.s, the picture: copper, bitplanes, sprites, EHB, dual playfield, HAM (frame 50 saved)
    cp tests/whd/display.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o display.slave display.s >/dev/null); then
        echo "FAIL whd display.s: vasm"; status=1
    else
        for t in "0|44,52=FFFF00 434,52=FF0000 434,230=FF0000 434,232=0000FF 44,332=00FF00 434,272=0000FF 434,332=FF00FF 10,100=0000FF 170,106=FFFFFF 170,130=FFFF00 10,360=FF00FF 600,360=00FFFF 600,358=FF00FF 690,52=0000FF" \
                 "1|44,52=770000 434,52=FF0000" \
                 "2|44,52=888888 434,52=FF0000 44,332=888888 434,272=0000FF" \
                 "3|44,52=FF0000 434,52=FF0011"; do
            n=${t%%|*}; want=${t#*|}
            rm -f "$W/shot.bmp"
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload display.slave Custom1=$n 2>&1); rc=$?
            got=$(python3 -I tests/bmppix.py "$W/shot.bmp" $want 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd display.s Custom1=$n (copper, bitplanes, sprites)"
            else echo "FAIL whd display.s Custom1=$n (exit $rc): $got"; echo "$out"; status=1; fi
        done
        # M8: the game's icon (its tool types are the options; "(Custom1=3)" is off), from the
        # host, as the Workbench starts it (WBStartup to ami68x's own WHDLoad) and from the Shell.
        # The Slave's name in other capitals than the file's, as AmigaDOS allows ("Game.slave"
        # for Game.Slave), and the tool types of a NewIcons image, not for WHDLoad, said nothing of
        mkdir -p "$W/game"
        cp "$W/display.slave" "$W/game/"
        python3 -I tests/whdicon.py "$W/game/Game.info" WHDLoad "Slave=Display.Slave" "(Custom1=3)" "Custom1=2" "PreLoad" \
            "*** DON'T EDIT THE FOLLOWING LINES!! ***" "IM1=}0-8!Q~(a#7" "IM2=}0-8!Q~(a#7"
        cp tests/whd/shellcmd.s "$W"/
        (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o shellcmd shellcmd.s >/dev/null)
        for t in "--whdload game/Game.info|game/shot.bmp" \
                 "-w WHDLoad $W/game/Game|game/shot.bmp" \
                 "./shellcmd WHDLoad Slave=game/display.slave Custom1=2|shot.bmp"; do
            cmd=${t%%|*}; shot=${t#*|}
            rm -f "$W/shot.bmp" "$W/game/shot.bmp"
            # the WHDLoad of the Workbench and of the Shell starts another ami68x and does not
            # wait: the output's pipe closes when that one ends
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" $cmd 2>&1); rc=$?
            got=$(python3 -I tests/bmppix.py "$W/$shot" 44,52=888888 434,52=FF0000 44,332=888888 434,272=0000FF 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ] && ! echo "$out" | grep -q "ignored"; then echo "ok   whd icon: ami68x ${cmd%% *} ... (tool types, Custom1=2)"
            else echo "FAIL whd icon: ami68x $cmd (exit $rc): $got"; echo "$out"; status=1; fi
        done
        # the game on a disk image (an HDF by tools/mkadf.py): copied to the host, run, and
        # what it wrote (here the frame saved) put back on the image; read with xdftool
        for t in "-w WHDLoad DH0:Gioco/Game" "./shellcmd CD DH0:Gioco + WHDLoad Slave=display.slave Custom1=2"; do
            rm -f "$W/g.hdf" "$W/shot.bmp"
            python3 tools/mkadf.py "$W/g.hdf" -n Giochi --size 4194304 "$W/game=Gioco" >/dev/null
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 60 "$OLDPWD/ami68x" -n -M DH0=g.hdf $t 2>&1); rc=$?
            if ! command -v xdftool >/dev/null; then
                [ $rc = 0 ] && echo "ok   whd icon on an HDF: ami68x ${t%% *} ... (exit 0; no xdftool to read it back)" \
                            || { echo "FAIL whd icon on an HDF: ami68x $t (exit $rc)"; echo "$out"; status=1; }
                continue
            fi
            xdftool "$W/g.hdf" read Gioco/shot.bmp "$W/shot.bmp" >/dev/null 2>&1
            got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 44,52=888888 434,52=FF0000 44,332=888888 434,272=0000FF 2>&1)
            clean=$(xdftool "$W/g.hdf" fsck 2>&1 | grep -c "Filesystem is clean")
            if [ $rc = 0 ] && [ "$got" = ok ] && [ "$clean" = 1 ]; then echo "ok   whd icon on an HDF: ami68x ${t%% *} ... (copied back, the disk clean)"
            else echo "FAIL whd icon on an HDF: ami68x $t (exit $rc, clean $clean): $got"; echo "$out"; status=1; fi
        done
    fi
    # the blitter against the beam: blitbeam.s, a blit over the plane being shown (frame 50 saved)
    cp tests/whd/blitbeam.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o blitbeam.slave blitbeam.s >/dev/null); then
        echo "FAIL whd blitbeam.s: vasm"; status=1
    else
        for t in "0|300,92=0000FF 300,232=0000FF 300,312=0000FF 300,392=FF0000 300,532=FF0000" \
                 "1|300,92=0000FF 300,232=0000FF 300,280=0000FF 300,332=FF0000 300,532=FF0000"; do
            n=${t%%|*}; want=${t#*|}
            for turbo in 1 4; do
                rm -f "$W/shot.bmp"
                out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload blitbeam.slave Custom1=$n Turbo=$turbo 2>&1); rc=$?
                got=$(python3 -I tests/bmppix.py "$W/shot.bmp" $want 2>&1)
                if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd blitbeam.s Custom1=$n Turbo=$turbo (a blit seen by the beam)"
                else echo "FAIL whd blitbeam.s Custom1=$n Turbo=$turbo (exit $rc): $got"; echo "$out"; status=1; fi
            done
        done
    fi
    # the part of the frame Fit=Zoom and Stretch show, and the place of AGA's wide fetches: fit.s
    cp tests/whd/fit.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o fit.slave fit.s >/dev/null); then
        echo "FAIL whd fit.s: vasm"; status=1
    else
        rm -f "$W/shot.bmp"
        out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDBOX=1 AMI68X_WHDSHOT=200:shot.bmp AMI68X_WHDKEYS=202:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload fit.slave AGA 2>&1); rc=$?
        got=$(echo "$out" | sed -n 's/^box frame [0-9]*: //p' | tr '\n' ' ')
        if [ $rc = 0 ] && [ "$got" = "34,32 640x512 130,64 446x352 34,32 640x312 " ]; then echo "ok   whd fit.s (the picture's place, from its first frame)"
        else echo "FAIL whd fit.s: the picture's place (exit $rc): $got"; echo "$out"; status=1; fi
        got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 36,200=FF0000 62,200=FF0000 70,200=0000FF 600,200=0000FF 2>&1)
        if [ "$got" = ok ]; then echo "ok   whd fit.s (FMODE 1 from DDFSTRT \$30, as Oscar's panel)"
        else echo "FAIL whd fit.s: FMODE 1 from DDFSTRT \$30: $got"; status=1; fi
    fi
    # M7: blitpaula.s, the CPU's cycles, the blitter's time, Paula's audio DMA (the WAV measured), joystick and mouse
    cp tests/whd/blitpaula.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o blitpaula.slave blitpaula.s >/dev/null); then
        echo "FAIL whd blitpaula.s: vasm"; status=1
    else
        rm -f "$W/bp.wav"
        out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDWAV=bp.wav AMI68X_WHDJOY=5:1,10:18 AMI68X_WHDMOUSE=15:10/-5/1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload blitpaula.slave 2>&1); rc=$?
        got=$(python3 -I tests/wavsquare.py "$W/bp.wav" 2216.8 18288 6096 2>&1)
        if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd blitpaula.s (blitter, Paula, joystick, mouse)"
        else echo "FAIL whd blitpaula.s (exit $rc): $got"; echo "$out"; status=1; fi
    fi
    # Paula's ADKCON (one channel driving another's period or volume) and the LED's filter: audio.s
    cp tests/whd/audio.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o audio.slave audio.s >/dev/null); then
        echo "FAIL whd audio.s: vasm"; status=1
    else
        for t in 1:per 2:vol 3:both 4:filter 5:oneshot; do
            n=${t%%:*}; m=${t#*:}
            rm -f "$W/a.wav"
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDWAV=a.wav AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload audio.slave Custom1=$n 2>&1); rc=$?
            got=$(python3 -I tests/wavmod.py "$W/a.wav" $m 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd audio.s Custom1=$n ($m)"
            else echo "FAIL whd audio.s Custom1=$n $m (exit $rc): $got"; echo "$out"; status=1; fi
        done
    fi
    # resload_Protect*: protect.s, the host's pages as WHDLoad's MMU; and the cases that must stop it
    cp tests/whd/protect.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o protect.slave protect.s >/dev/null); then
        echo "FAIL whd protect.s: vasm"; status=1
    else
        for t in "0|0|" \
                 "1|103|Word Write to \$00005004, in the resload_ProtectWrite area" \
                 "2|103|Long Read from \$00006004, in the resload_ProtectRead area" \
                 "3|121|the area meets the page the SSP points to" \
                 "4|129|the instruction at \$00007000 was changed" \
                 "5|121|no protected area is exactly this one" \
                 "6|103|Byte Read from \$00006011, in the resload_ProtectReadWrite area"; do
            n=${t%%|*}; r=${t#*|}; want=${r%%|*}; pat=${r#*|}
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload protect.slave Custom1=$n 2>&1); rc=$?
            case "$out" in *"$pat"*) ok=1 ;; *) ok=0 ;; esac
            if [ $rc = "$want" ] && [ $ok = 1 ]; then echo "ok   whd protect.s Custom1=$n (exit $rc)"
            else echo "FAIL whd protect.s Custom1=$n (exit $rc, expected $want \"$pat\")"; echo "$out"; status=1; fi
        done
    fi
    # a Slave made for WHDLoad 13 (like Cannon Fodder CD32): PL_S of 2 bytes, PL_L at an odd address
    cp tests/whd/patch13.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o patch13.slave patch13.s >/dev/null); then
        echo "FAIL whd patch13.s: vasm"; status=1
    else
        out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload patch13.slave 2>&1); rc=$?
        if [ $rc = 0 ]; then echo "ok   whd patch13.s (patch list of a WHDLoad 13 Slave)"
        else echo "FAIL whd patch13.s (exit $rc)"; echo "$out"; status=1; fi
    fi
    # AGA: aga.s (8 planes, FMODE, the 24-bit palette, HAM8, BPLAM, PF2OF, sprite banks
    # and 32 pixels, BPLCON1 within a fetch unit), then display.s on the AGA chips: its OCS picture unchanged
    cp tests/whd/aga.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o aga.slave aga.s >/dev/null); then
        echo "FAIL whd aga.s: vasm"; status=1
    else
        rm -f "$W/shot.bmp"
        out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload aga.slave 2>&1); rc=$?
        got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 100,52=112233 100,112=ADBECF 100,172=FF0000 40,232=445566 100,232=FC5566 100,292=00FF00 10,292=000000 100,352=0000FF 202,412=FFFF00 212,412=FFFF00 100,412=000000 40,492=112233 60,492=112233 300,492=112233 40,470=000000 2>&1)
        if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd aga.s (AGA: FMODE, palette, HAM8, BPLAM, PF2OF, sprites, scroll)"
        else echo "FAIL whd aga.s (exit $rc): $got"; echo "$out"; status=1; fi
        # without ReqAGA, as old Slaves: the "AGA" in its name gives the AGA chips; ECS takes them away
        if (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -DNOREQ=1 -o noreq.slave aga.s >/dev/null); then
            rm -f "$W/shot.bmp"
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload noreq.slave 2>&1); rc=$?
            got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 100,52=112233 100,232=FC5566 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd aga.s without ReqAGA: AGA from the Slave's name"
            else echo "FAIL whd aga.s without ReqAGA (exit $rc): $got"; echo "$out"; status=1; fi
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload noreq.slave ECS 2>&1); rc=$?
            if [ $rc = 143 ]; then echo "ok   whd aga.s without ReqAGA, ECS: no AGA chips"
            else echo "FAIL whd aga.s without ReqAGA, ECS (exit $rc, want 143)"; echo "$out"; status=1; fi
        else echo "FAIL whd aga.s -DNOREQ: vasm"; status=1; fi
    fi
    for t in "0|44,52=FFFF00 434,52=FF0000 434,230=FF0000 434,232=0000FF 44,332=00FF00 434,272=0000FF 434,332=FF00FF 10,100=0000FF 170,106=FFFFFF 170,130=FFFF00 10,360=FF00FF 600,360=00FFFF 600,358=FF00FF 690,52=0000FF" \
             "1|44,52=7F0000 434,52=FF0000" \
             "2|44,52=888888 434,52=FF0000 44,332=888888 434,272=0000FF" \
             "3|44,52=FF0000 434,52=FF0011"; do
        n=${t%%|*}; want=${t#*|}
        rm -f "$W/shot.bmp"
        out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload display.slave Custom1=$n AGA 2>&1); rc=$?
        got=$(python3 -I tests/bmppix.py "$W/shot.bmp" $want 2>&1)
        if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd display.s Custom1=$n AGA (the OCS picture on AGA)"
        else echo "FAIL whd display.s Custom1=$n AGA (exit $rc): $got"; echo "$out"; status=1; fi
    done
    # AMI68X_WHDSTATS: 50 frames in real time (1 s), the host's figures at the end
    out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSTATS=1 AMI68X_WHDKEYS=50:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload display.slave 2>&1); rc=$?
    pct=$(echo "$out" | sed -n 's/^  50 frames, 1\.0 s of Amiga time in .* s: \([0-9]*\)% of real time$/\1/p')
    if [ $rc = 0 ] && [ -n "$pct" ] && [ "$pct" -ge 90 ] && [ "$pct" -le 110 ] \
       && echo "$out" | grep -q "^  host work per frame: " && echo "$out" | grep -q "^  frames late: " \
       && echo "$out" | grep -q "^  audio: not to the host"; then echo "ok   whd AMI68X_WHDSTATS (50 frames in 1 s)"
    else echo "FAIL whd AMI68X_WHDSTATS (exit $rc)"; echo "$out"; status=1; fi
    # the pace of the picture on displays made up by AMI68X_WHDFAKEVSYNC: locked to a 50 Hz
    # or 100 Hz display (each frame 1 or 2 refreshes, a new one every 20 ms), the clock on a
    # 60 Hz one, and Blend there (5/6 of a frame a refresh)
    for t in "50||the display keeps time|hold 1 20.0" "100||each frame shown 2 times|hold 2 20.0" \
             "60||the clock keeps time|" "60|Blend|frames blended|blend 0.832"; do
        IFS='|'; set -- $t; unset IFS
        rm -f "$W/pres.log"
        out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSTATS=1 AMI68X_WHDFAKEVSYNC=$1 AMI68X_WHDPRESLOG=pres.log AMI68X_WHDKEYS=150:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload display.slave $2 2>&1); rc=$?
        got=ok
        if [ -n "$4" ]; then got=$(python3 -I tests/whdpres.py "$W/pres.log" $4 2>&1); fi
        if [ $rc = 0 ] && echo "$out" | grep -q "$3" && [ "$got" = ok ]; then echo "ok   whd display pace, a $1 Hz display${2:+ $2}: $3"
        else echo "FAIL whd display pace, a $1 Hz display${2:+ $2} (exit $rc): $got"; echo "$out"; status=1; fi
    done
    # kickemu: kick.s on images by tests/whdkick.py (not a Kickstart); by name, by CRC16,
    # word-swapped, encrypted with rom.key; the cases that must stop it; then the
    # Workbench's DEVS:Kickstarts, on the host and on an HDF, given to the game
    cp tests/whd/kick.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o kick.slave kick.s >/dev/null \
              && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -DOLD=1 -o kickold.slave kick.s >/dev/null); then
        echo "FAIL whd kick.s: vasm"; status=1
    else
        mkdir -p "$W/home"
        for t in "kick.slave|plain kick34005.A500|0|" "kickold.slave|plain kick34005.A500|0|" \
                 "kick.slave|plain amiga-os-130.rom|0|" "kick.slave|swapped kick34005.A500|0|" \
                 "kick.slave|encrypted amiga-os-130.rom rom.key|0|" "kickold.slave|encrypted kick34005.A500|133|rom.key is missing" \
                 "kick.slave|other kick34005.A500|134|has CRC16 \$BEEF, the Slave wants \$C0DE" \
                 "kick.slave|none|133|kick00000.none (CRC16 \$1234) or kick34005.A500 (CRC16 \$C0DE), 256 KB, is not in"; do
            sl=${t%%|*}; r=${t#*|}; mk=${r%%|*}; r=${r#*|}; want=${r%%|*}; pat=${r#*|}
            rm -rf "$W/ks"; mkdir -p "$W/ks"
            set -- $mk
            [ "$1" = none ] || python3 -I tests/whdkick.py "$1" "$W/ks/$2" ${3:+"$W/ks/$3"}
            out=$(cd "$W" && HOME="$W/home" AMI68X_KICKSTARTS="$W/ks" AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload $sl 2>&1); rc=$?
            ok=1; [ -z "$pat" ] || case "$out" in *"$pat"*) ;; *) ok=0 ;; esac
            if [ $rc = "$want" ] && [ $ok = 1 ]; then echo "ok   whd kick.s $sl, $mk (exit $rc)"
            else echo "FAIL whd kick.s $sl, $mk (exit $rc, expected $want \"$pat\")"; echo "$out"; status=1; fi
        done
        mkdir -p "$W/devs/Kickstarts"
        python3 -I tests/whdkick.py plain "$W/devs/Kickstarts/kick34005.A500"
        rm -f "$W/k.hdf"
        python3 tools/mkadf.py "$W/k.hdf" -n Sys --size 2097152 "$W/devs=Devs" >/dev/null
        for t in "-A DEVS=$W/devs|$W/devs/Kickstarts/kick34005.A500" "-M DH0=k.hdf -A DEVS=DH0:Devs|/kick34005.A500"; do
            opts=${t%%|*}; pat=${t#*|}
            out=$(cd "$W" && HOME="$W/home" AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDTRACE=1 AMI68X_LANG=en timeout 60 "$OLDPWD/ami68x" -n $opts ./shellcmd WHDLoad Slave=kick.slave 2>&1); rc=$?
            case "$out" in *"[whd] Kickstart "*"$pat (CRC16 \$C0DE)"*) ok=1 ;; *) ok=0 ;; esac
            case "$out" in *TDREASON_OK*) ;; *) ok=0 ;; esac
            if [ $rc = 0 ] && [ $ok = 1 ]; then echo "ok   whd kick.s from the Shell, DEVS:Kickstarts (${opts%% *} ...)"
            else echo "FAIL whd kick.s from the Shell, DEVS:Kickstarts ($opts, exit $rc)"; echo "$out"; status=1; fi
        done
    fi
    # resload_Delta: delta.s on WDelta files by tests/whddelta.py; the damaged ones stop it
    cp tests/whd/delta.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o delta.slave delta.s >/dev/null); then
        echo "FAIL whd delta.s: vasm"; status=1
    else
        for t in "good|0|" "header|137|is not a WDelta file" "input|138|are not those the WDelta file is for" \
                 "short|139|does not apply" "output|140|does not have the CRC16 expected"; do
            k=${t%%|*}; r=${t#*|}; want=${r%%|*}; pat=${r#*|}
            python3 -I tests/whddelta.py "$k" "$W"
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload delta.slave 2>&1); rc=$?
            ok=1; [ -z "$pat" ] || case "$out" in *"$pat"*) ;; *) ok=0 ;; esac
            if [ $rc = "$want" ] && [ $ok = 1 ]; then echo "ok   whd delta.s $k (exit $rc)"
            else echo "FAIL whd delta.s $k (exit $rc, expected $want \"$pat\")"; echo "$out"; status=1; fi
        done
    fi
    # AGA scan doubling (FMODE BSCAN2, SSCAN2) and sprites in the border (BPLCON3 BRDSPRT)
    cp tests/whd/scan.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o scan.slave scan.s >/dev/null); then
        echo "FAIL whd scan.s: vasm"; status=1
    else
        rm -f "$W/shot.bmp"
        out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload scan.slave 2>&1); rc=$?
        got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 100,32=000033 100,34=000033 100,36=00FF00 100,38=00FF00 100,40=000033 12,86=000033 12,88=FF0000 12,90=FF0000 12,92=0000FF 12,94=0000FF 2>&1)
        if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd scan.s (BSCAN2, SSCAN2, BRDSPRT)"
        else echo "FAIL whd scan.s (exit $rc): $got"; echo "$out"; status=1; fi
    fi
    # PAL and NTSC: the Agnus ID, the E clock, the monitor, the lines of a frame, BEAMCON0's PAL bit, the picture
    cp tests/whd/ntsc.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o ntsc.slave ntsc.s >/dev/null); then
        echo "FAIL whd ntsc.s: vasm"; status=1
    else
        for k in "PAL||0|704x568" "NTSC|Custom1=1 NTSC|0|704x470" "PAL option|NTSC PAL|0|704x568" "NTSC unexpected|NTSC|143|"; do
            IFS='|'; set -- $k; unset IFS
            name=$1; opts=$2; want=$3; size=$4
            rm -f "$W/shot.bmp"
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDSHOT=3:shot.bmp AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload ntsc.slave $opts 2>&1); rc=$?
            got=""; [ -z "$size" ] || got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(26); w,h=struct.unpack("<ii",d[18:26]); print("%dx%d"%(w,abs(h)))' "$W/shot.bmp" 2>&1)
            if [ $rc = "$want" ] && [ "$got" = "$size" ]; then echo "ok   whd ntsc.s $name (exit $rc${size:+, $size})"
            else echo "FAIL whd ntsc.s $name (exit $rc, expected $want; picture $got, expected $size)"; echo "$out"; status=1; fi
        done
    fi
    # the CPU's speed: Turbo, Turbo=Auto, the game's .ami68x file (the turns of a loop in 10 frames)
    cp tests/whd/turbo.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o turbo.slave turbo.s >/dev/null); then
        echo "FAIL whd turbo.s: vasm"; status=1
    else
        rm -f "$W/turbo.ami68x"
        for k in "A500||0|" "A500, never waits|Custom2=1|0|" "Turbo|Custom1=4 Turbo|0|" "Turbo=2|Custom1=2 Turbo=2|0|" \
                 "Turbo=8|Custom1=8 Turbo=8|0|" "Turbo=1|Turbo=1|0|" "Auto, late|Custom1=4 Turbo=Auto|0|" \
                 "Auto, never waits|Turbo=Auto Custom2=1|0|" "Turbo unexpected|Turbo|143|" "Turbo=9 refused|Turbo=9|20|" \
                 "turbo.ami68x Turbo=Auto|Custom1=4|0|Turbo=Auto" "turbo.ami68x Turbo=2|Custom1=2|0|Turbo=2" \
                 "turbo.ami68x, NoTurbo over it|NoTurbo|0|Turbo=Auto"; do
            IFS='|'; set -- $k; unset IFS
            name=$1; opts=$2; want=$3; prefs=$4
            if [ -n "$prefs" ]; then echo "$prefs" > "$W/turbo.ami68x"; else rm -f "$W/turbo.ami68x"; fi
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload turbo.slave $opts 2>&1); rc=$?
            if [ $rc = "$want" ]; then echo "ok   whd turbo.s $name (exit $rc)"
            else echo "FAIL whd turbo.s $name (exit $rc, expected $want)"; echo "$out"; status=1; fi
        done
        rm -f "$W/turbo.ami68x"
        # a known game (known_games in whd_resload.c): ZoolAGA.Slave starts with Turbo; NoTurbo and its .ami68x file over it
        cp "$W/turbo.slave" "$W/ZoolAGA.Slave"
        for k in "known game ZoolAGA: Turbo|Custom1=4|0|" "known game, NoTurbo|NoTurbo|0|" "known game, ZoolAGA.ami68x Turbo=1||0|Turbo=1"; do
            IFS='|'; set -- $k; unset IFS
            name=$1; opts=$2; want=$3; prefs=$4
            if [ -n "$prefs" ]; then echo "$prefs" > "$W/ZoolAGA.ami68x"; else rm -f "$W/ZoolAGA.ami68x"; fi
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload ZoolAGA.Slave $opts 2>&1); rc=$?
            if [ $rc = "$want" ]; then echo "ok   whd turbo.s $name (exit $rc)"
            else echo "FAIL whd turbo.s $name (exit $rc, expected $want)"; echo "$out"; status=1; fi
        done
        rm -f "$W/ZoolAGA.ami68x" "$W/ZoolAGA.Slave"
    fi
    # SteadyColors: COLOR17 cycled for the pointer and used by the picture (Monkey Island);
    # the option, the game's .ami68x file, NoSteadyColors over it (frame 50 saved)
    cp tests/whd/steady.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o steady.slave steady.s >/dev/null); then
        echo "FAIL whd steady.s: vasm"; status=1
    else
        for k in "the picture pulses, as on an Amiga||FFFFFF|" "SteadyColors|SteadyColors|0000BB|" \
                 "steady.ami68x SteadyColors=1||0000BB|SteadyColors=1" \
                 "steady.ami68x, NoSteadyColors over it|NoSteadyColors|FFFFFF|SteadyColors=1"; do
            IFS='|'; set -- $k; unset IFS
            name=$1; opts=$2; pf=$3; prefs=$4
            if [ -n "$prefs" ]; then echo "$prefs" > "$W/steady.ami68x"; else rm -f "$W/steady.ami68x"; fi
            rm -f "$W/shot.bmp"
            out=$(cd "$W" && SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload steady.slave $opts 2>&1); rc=$?
            # colour 17 of the picture, colour 1 below it, the sprite (always the cycle)
            got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 44,52=$pf 434,52=$pf 44,332=FF0000 170,106=FFFFFF 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ]; then echo "ok   whd steady.s $name"
            else echo "FAIL whd steady.s $name (exit $rc): $got"; echo "$out"; status=1; fi
        done
        rm -f "$W/steady.ami68x"
        # Filter= and Fit=: the default, ~/.ami68x/whdload.prefs, an option over it, a wrong value,
        # FullScreen=Yes as the settings window writes it;
        # only the window changes: the frame is the same
        for k in "the default||Filter=HD Fit=Stretch|" "whdload.prefs||Filter=Soft Fit=Zoom|Filter=Soft" \
                 "an option over whdload.prefs|Filter=Smooth|Filter=Smooth Fit=Zoom|Filter=Soft" \
                 "ultra, HD where the card cannot|Filter=Ultra|Filter=Ultra Fit=Stretch|" "the options|Filter=sharp Fit=frame|Filter=Sharp Fit=Frame|" "a wrong value|Filter=Blur|usage|" \
                 "FullScreen=Yes in whdload.prefs (the settings window)||Filter=HD Fit=Zoom FullScreen|FullScreen=Yes"; do
            IFS='|'; set -- $k; unset IFS
            name=$1; opts=$2; want=$3; prefs=$4
            rm -rf "$W/home"; mkdir -p "$W/home/.ami68x"
            [ -n "$prefs" ] && printf '%s\nFit=Zoom\n' "$prefs" > "$W/home/.ami68x/whdload.prefs"
            rm -f "$W/shot.bmp"
            out=$(cd "$W" && HOME="$W/home" SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDTRACE=1 AMI68X_WHDSHOT=50:shot.bmp AMI68X_WHDKEYS=52:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload steady.slave $opts 2>&1); rc=$?
            if [ "$want" = usage ]; then
                if [ $rc = 20 ] && echo "$out" | grep -q "Fit=Stretch|Zoom|Frame"; then echo "ok   whd video $name"
                else echo "FAIL whd video $name (exit $rc)"; echo "$out" | tail -5; status=1; fi
                continue
            fi
            got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 44,52=FFFFFF 434,52=FFFFFF 44,332=FF0000 170,106=FFFFFF 2>&1)
            if [ $rc = 0 ] && [ "$got" = ok ] && echo "$out" | grep -q "the picture: $want\$"; then echo "ok   whd video $name"
            else echo "FAIL whd video $name (exit $rc): $got"; echo "$out" | grep "the picture" ; status=1; fi
        done
        # the filter button (the bar's fourth): the game remembers it in its .ami68x file, with what the file
        # already said; every game's filter chosen again is no choice of its own; an option counts over it
        rm -rf "$W/home" "$W/steady.ami68x"; mkdir -p "$W/home/.ami68x"; printf 'Filter=Super\nFit=Zoom\n' > "$W/home/.ami68x/whdload.prefs"
        flt() { (cd "$W" && HOME="$W/home" SDL_VIDEODRIVER=dummy AMI68X_WHDUI=$1 AMI68X_AUDIO=none AMI68X_WHDTRACE=1 AMI68X_WHDKEYS=40:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload steady.slave $2 2>&1) | sed -n 's/.*the picture: Filter=\([A-Za-z]*\) .*/\1/p'; }
        own() { tr '\n' ' ' < "$W/steady.ami68x"; }
        a=$(flt 10:tool=3); f1=$(own); b=$(flt 99:tool=3); c=$(flt 99:tool=3 Filter=Soft)
        d=$(flt 10:tool=3,14:tool=3,18:tool=3,22:tool=3,26:tool=3); f2=$(own); e=$(flt 99:tool=3)
        echo SteadyColors=1 > "$W/steady.ami68x"; g=$(flt 10:tool=3); f3=$(own)
        if [ "$a $b $c $d $e $g" = "Super HD Soft HD Super Super" ] && [ "$f1|$f2|$f3" = "Filter=HD ||SteadyColors=1 Filter=HD " ] \
            && grep -q '^Filter=Super' "$W/home/.ami68x/whdload.prefs"; then echo "ok   whd video the filter button, remembered for the game"
        else echo "FAIL whd video the filter button ($a $b $c $d $e $g; $f1|$f2|$f3)"; status=1; fi
        rm -f "$W/steady.ami68x"
        # opened as Explorer does it (a double click on the file): ami68x file.slave is the game;
        # a floppy that is not AmigaDOS (a game that boots by itself) is refused with a message
        rm -rf "$W/home"; mkdir -p "$W/home"
        out=$(cd "$W" && HOME="$W/home" SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDTRACE=1 AMI68X_WHDKEYS=12:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" steady.slave 2>&1); rc=$?
        if [ $rc = 0 ] && echo "$out" | grep -q "the picture: Filter=HD"; then echo "ok   whd steady.slave opened as a file (no --whdload)"
        else echo "FAIL whd steady.slave opened as a file (exit $rc)"; echo "$out" | tail -5; status=1; fi
        # a game in its LhA archive, as it comes from the Internet: unpacked once into
        # ~/.ami68x/WHDLoad/<name> (the game's saves stay there), again when the archive changes
        if command -v python3 >/dev/null; then
            rm -rf "$W/lz"; mkdir -p "$W/lz/Gioco"; cp "$W/steady.slave" "$W/lz/Gioco/Gioco.slave"; echo "leggimi" > "$W/lz/Gioco/ReadMe"
            python3 tools/gen_lha.py "$W/Gioco.lha" -C "$W/lz" Gioco/Gioco.slave Gioco/ReadMe >/dev/null
            G="$W/home/.ami68x/WHDLoad/Gioco"
            run_lha() { (cd "$W" && HOME="$W/home" SDL_VIDEODRIVER=dummy AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDTRACE=1 AMI68X_WHDKEYS=12:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" "$@" 2>&1); }
            out=$(run_lha Gioco.lha); rc=$?
            if [ $rc = 0 ] && echo "$out" | grep -q "the picture: Filter=HD" && [ -f "$G/Gioco/Gioco.slave" ] && [ -f "$G/.ami68x-from" ]; then
                echo "ok   whd a game's .lha opened as a file: unpacked and started"
            else echo "FAIL whd a game's .lha opened as a file (exit $rc)"; echo "$out" | tail -5; status=1; fi
            echo "salvato" > "$G/Gioco/ReadMe"
            out=$(run_lha Gioco.lha); rc=$?
            if [ $rc = 0 ] && echo "$out" | grep -q "the picture:" && grep -q salvato "$G/Gioco/ReadMe"; then echo "ok   whd the same .lha again: not unpacked again"
            else echo "FAIL whd the same .lha again (exit $rc)"; echo "$out" | tail -5; status=1; fi
            touch -t 200101010000 "$W/Gioco.lha"
            out=$(run_lha Gioco.lha); rc=$?
            if [ $rc = 0 ] && grep -q leggimi "$G/Gioco/ReadMe"; then echo "ok   whd the .lha changed: unpacked again"
            else echo "FAIL whd the .lha changed (exit $rc)"; echo "$out" | tail -5; status=1; fi
            python3 tools/gen_lha.py "$W/Altro.lha" -C "$W/lz" Gioco/ReadMe >/dev/null
            out=$(run_lha Altro.lha); rc=$?
            if [ $rc = 0 ] && echo "$out" | grep -q "Altro.lha holds no WHDLoad game" && [ ! -e "$W/Altro" ] && [ ! -e "$W/home/.ami68x/WHDLoad/Altro" ]; then
                echo "ok   whd an .lha with no game in it: asked, nothing unpacked"
            else echo "FAIL whd an .lha with no game in it (exit $rc)"; echo "$out" | tail -5; status=1; fi
            rm -rf "$W/lz" "$W/Gioco.lha" "$W/Altro.lha"
        fi
        head -c 901120 /dev/zero > "$W/boot.adf"
        out=$(cd "$W" && HOME="$W/home" SDL_VIDEODRIVER=dummy AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" boot.adf 2>&1); rc=$?
        if [ $rc = 0 ] && echo "$out" | grep -q "boot.adf: not an AmigaDOS disk"; then echo "ok   a floppy that is not AmigaDOS, opened as a file: refused"
        else echo "FAIL a floppy that is not AmigaDOS, opened as a file (exit $rc)"; echo "$out" | tail -5; status=1; fi
        rm -rf "$W/home" "$W/boot.adf"
    fi
    # the 31 kHz modes: BEAMCON0 VARBEAMEN, HTOTAL/VTOTAL, the blanking, ECS super hires
    cp tests/whd/vga.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o vga.slave vga.s >/dev/null); then
        echo "FAIL whd vga.s: vasm"; status=1
    else
        rm -f "$W/shot.bmp"
        out=$(cd "$W" && AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSHOT=20:shot.bmp AMI68X_WHDKEYS=22:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload vga.slave 2>&1); rc=$?
        got=$(python3 -I tests/bmppix.py "$W/shot.bmp" 19,20=000033 20,20=FFFF00 21,20=000033 22,20=FFFF00 20,21=000033 594,20=FFFF00 595,20=000033 596,20=000033 20,496=000033 2>&1)
        size=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(26); w,h=struct.unpack("<ii",d[18:26]); print("%dx%d"%(w,abs(h)))' "$W/shot.bmp" 2>&1)
        if [ $rc = 0 ] && [ "$got" = ok ] && [ "$size" = 672x497 ]; then echo "ok   whd vga.s (31 kHz: 525 lines, 672 x 497 super hires)"
        else echo "FAIL whd vga.s (exit $rc, picture $size): $got"; echo "$out"; status=1; fi
    fi
    # states: saved at frame 30 with Custom1=0, loaded at frame 10 of a run
    # with Custom1=1: frame 60 as in the first run, not as without the state;
    # a state missing, damaged, or of another Slave changes nothing
    cp tests/whd/state.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o state.slave state.s >/dev/null); then
        echo "FAIL whd state.s: vasm"; status=1
    else
        rm -f "$W"/st-*.bmp "$W/state.state"
        sr() { (cd "$W" && AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDKEYS=62:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload state.slave "$@" 2>&1); }
        o1=$(AMI68X_WHDSTATE=30:s AMI68X_WHDSHOT=60:st-a.bmp sr Custom1=0); r1=$?
        o2=$(AMI68X_WHDSTATE=10:l AMI68X_WHDSHOT=60:st-c.bmp sr Custom1=1); r2=$?
        o3=$(AMI68X_WHDSHOT=60:st-n.bmp sr Custom1=1); r3=$?
        if [ $r1$r2$r3 = 000 ] && cmp -s "$W/st-a.bmp" "$W/st-c.bmp" && ! cmp -s "$W/st-a.bmp" "$W/st-n.bmp" &&
           [ -f "$W/state.state" ]; then echo "ok   whd state.s: a state saved, loaded in another run"
        else echo "FAIL whd state.s: save and load (exit $r1 $r2 $r3)"; echo "$o1"; echo "$o2"; status=1; fi
        head -c 100 "$W/state.state" > "$W/bad.state"
        printf 'AMI68XS9' > "$W/old.state"; tail -c +9 "$W/state.state" >> "$W/old.state"
        (cd "$W" && AMI68X_WHDNODISP=1 AMI68X_AUDIO=none AMI68X_WHDSTATEFILE=other.state AMI68X_WHDSTATE=5:s AMI68X_WHDKEYS=7:59 \
            timeout 30 "$OLDPWD/ami68x" --whdload scan.slave >/dev/null 2>&1)
        for k in "nothing.state|no state saved" "bad.state|the state file is damaged" "old.state|another version of ami68x" \
                 "other.state|the state is of another game"; do
            f=${k%%|*}; msg=${k#*|}
            o=$(AMI68X_WHDSTATEFILE=$f AMI68X_WHDSTATE=10:l AMI68X_WHDSHOT=60:st-x.bmp sr Custom1=1); r=$?
            case "$o" in *"$msg"*) m=1 ;; *) m=0 ;; esac
            if [ $r = 0 ] && [ $m = 1 ] && cmp -s "$W/st-n.bmp" "$W/st-x.bmp"; then echo "ok   whd state.s: $f refused ($msg)"
            else echo "FAIL whd state.s: $f (exit $r)"; echo "$o"; status=1; fi
        done
        # the slots: 1 from a run with Custom1=0, 2 from one with Custom1=1; each gives its own run back
        st() { if [ $1 = 0 ]; then echo "ok   whd state.s: $2"; else echo "FAIL whd state.s: $2"; echo "$o"; status=1; fi; }
        same() { cmp -s "$W/st-$1.bmp" "$W/st-$2.bmp"; }
        o=$(AMI68X_WHDSTATE=30:s2 sr Custom1=1); r=$?
        [ $r = 0 ] && [ -f "$W/state.2.state" ] && case "$o" in *"State 2 saved"*) true ;; *) false ;; esac; a=$?
        o=$(AMI68X_WHDSTATE=10:l2 AMI68X_WHDSHOT=60:st-x.bmp sr Custom1=0); r=$?
        [ $a$r = 00 ] && same x n; a=$?
        o=$(AMI68X_WHDSTATE=10:l1 AMI68X_WHDSHOT=60:st-x.bmp sr Custom1=1); r=$?
        [ $a$r = 00 ] && same x a; st $? "two slots, each its own state"
        o=$(AMI68X_WHDSTATE=10:l3 AMI68X_WHDSHOT=60:st-x.bmp sr Custom1=1); r=$?
        [ $r = 0 ] && same x n && case "$o" in *"no state saved in slot 3"*) true ;; *) false ;; esac; st $? "an empty slot"
        # a state of before the slots: no picture and no date after it; and the picture of a new one
        o=$(python3 -I - "$W" 2>&1 <<'PY'
import struct, sys
w = sys.argv[1]
b = open(w + "/state.state", "rb").read()
when, tw, th, body, s, kick, z, m = struct.unpack("<qIIIIII8s", b[-40:])
assert m == b"AMI68XT1" and tw == 210 and th == 192 or tw <= 256 and th <= 192 and max(tw, th) >= 192, (m, tw, th)
assert body + tw * th * 3 + 40 == len(b) and len(set(b[body:-40])) > 1
open(w + "/st0.state", "wb").write(b[:body])
PY
); a=$?
        o=$o$(AMI68X_WHDSTATEFILE=st0.state AMI68X_WHDSTATE=10:l AMI68X_WHDSHOT=60:st-x.bmp sr Custom1=1); r=$?
        [ $a$r = 00 ] && same x a; st $? "a state of before the slots, without a picture"
        # Resume=: the newest state that is whole (now slot 2, Custom1=1), from the first frame
        mkdir -p "$W/hst/.ami68x"
        rs() { AMI68X_WHDSHOT=60:st-x.bmp HOME="$W/hst" sr "$@"; }
        o=$(rs Custom1=0 Resume=Yes); r=$?
        [ $r = 0 ] && same x n; st $? "Resume=Yes: on from the last state"
        o=$(rs Custom1=1); r=$?; a=$( [ $r = 0 ] && same x n; echo $?)
        o=$(AMI68X_WHDSTATE=40:s rs Custom1=0 Resume=No); r=$?; same x a; b=$?
        [ $r$a$b = 000 ]; st $? "Resume=No, and Ask without a window: from the start"
        printf 'Filter=Sharp\nFit=Zoom\nResume=Yes\n' > "$W/hst/.ami68x/whdload.prefs"
        o=$(rs Custom1=1); r=$?; a=$( [ $r = 0 ] && same x a; echo $?)
        o=$(rs Custom1=1 Resume=No); r=$?
        [ $r$a = 00 ] && same x n; st $? "Resume=Yes in whdload.prefs, the option over it"
        # the newest one damaged in the middle: the one before it
        python3 -I -c "
import sys
b = bytearray(open(sys.argv[1], 'rb').read()); b[2000] ^= 255
open(sys.argv[1], 'wb').write(b)" "$W/state.state"
        o=$(rs Custom1=0 Resume=Yes); r=$?
        [ $r = 0 ] && same x n && case "$o" in *"State 2 loaded"*) true ;; *) false ;; esac; st $? "a damaged state is not resumed"
        rm -f "$W/hst/.ami68x/whdload.prefs" "$W"/state*.state

        # the panel, on SDL's dummy display with simulated events: saved to an empty slot at once,
        # over a state only after the question; the game's frames as if it had not been there
        ui() { (cd "$W" && AMI68X_WHDUI=$1 && export AMI68X_WHDUI && shift && HOME="$W/hst" SDL_VIDEODRIVER=dummy AMI68X_WHDFAST=1 AMI68X_AUDIO=none \
                AMI68X_WHDSHOT=60:st-x.bmp AMI68X_WHDKEYS=62:59 AMI68X_LANG=en timeout 60 "$OLDPWD/ami68x" --whdload state.slave "$@" 2>&1); }
        says() { case "$o" in *"$1"*) true ;; *) false ;; esac; }
        # colour R,G,B in at least n pixels of a picture of the window
        has() { python3 -I -c "
import struct, sys
b = open(sys.argv[1], 'rb').read(); o, = struct.unpack_from('<I', b, 10); bpp, = struct.unpack_from('<H', b, 28)
r, g, bl = (int(x, 16) for x in sys.argv[2].split(',')); k = bpp // 8
n = sum(1 for i in range(o, len(b) - 2, k) if b[i] == bl and b[i + 1] == g and b[i + 2] == r)
sys.exit(n < int(sys.argv[3]))" "$W/$1" "$2" "$3"; }
        o=$(ui 20:tool=0,shot=ui-save.bmp,key=3 Custom1=1 Resume=No); r=$?
        [ $r = 0 ] && [ -f "$W/state.3.state" ] && same x n && says "State 3 saved" && has ui-save.bmp 16,18,1D 20000; st $? "the panel: saved in an empty slot, no question"
        s0=$(cksum < "$W/state.3.state")
        o=$(ui 25:tool=0,key=3,shot=ui-over.bmp,key=Escape,key=Escape,30:key=F10 Custom1=0 Resume=No)
        s1=$(cksum < "$W/state.3.state")
        ! says "saved" && [ "$s0" = "$s1" ] && has ui-over.bmp 3A,5C,9C 500; a=$?
        o=$(ui 25:tool=0,key=3,key=Return Custom1=0 Resume=No)
        [ $a = 0 ] && says "State 3 saved" && [ "$(cksum < "$W/state.3.state")" != "$s0" ]; st $? "the panel: over a state only after the question"
        o=$(ui "10:key=Shift+F11,key=F10,key=3,key=Return" Custom1=1 Resume=No); r=$?
        [ $r = 0 ] && same x a && says "State 3 loaded"; st $? "the panel: a state loaded, from the keyboard; its keys not the game's"
        o=$(ui 10:tool=1,key=5,click=2/300,20:shot=ui-none.bmp Custom1=1 Resume=No); r=$?
        [ $r = 0 ] && same x n && ! says loaded; st $? "the panel: an empty slot cannot be loaded, a click outside closes it"
        o=$(ui size=300x330,20:tool=0,shot=ui-list.bmp,key=Down,key=Return Custom1=1 Resume=No); r=$?
        [ $r = 0 ] && has ui-list.bmp 3A,5C,9C 500 && [ -f "$W/state.4.state" ]; st $? "the panel in a small window: a list"
        rm -f "$W/state.4.state"
        # the question at the start
        o=$(ui shot=ui-ask.bmp,key=Return Custom1=1); r=$?
        [ $r = 0 ] && same x a && has ui-ask.bmp 3A,5C,9C 500 && [ ! -f "$W/hst/.ami68x/whdload.prefs" ]; st $? "Resume=Ask: yes"
        o=$(ui key=Escape Custom1=1); r=$?
        [ $r = 0 ] && same x n && ! says loaded; st $? "Resume=Ask: from the start"
        printf 'Filter=CRT\nFit=Zoom\nFullScreen=Yes\n' > "$W/hst/.ami68x/whdload.prefs"
        o=$(ui key=Space,key=Return Custom1=1); r=$?; a=$( [ $r = 0 ] && same x a; echo $?)
        o=$(ui 50:shot=ui-none.bmp Custom1=1); r=$?         # not asked: the panel would be cancelled
        [ $r$a = 00 ] && same x a && [ "$(tr '\n' ' ' < "$W/hst/.ami68x/whdload.prefs")" = "Filter=CRT Fit=Zoom FullScreen=Yes Resume=Yes " ]
        st $? "Resume=Ask: always, remembered for every game"
        rm -f "$W/hst/.ami68x/whdload.prefs"
        printf x > "$W/state.3.state"
        o=$(ui shot=ui-none.bmp Custom1=1); r=$?
        [ $r = 0 ] && same x n && ! says loaded && ! has ui-none.bmp 3A,5C,9C 500; st $? "Resume=Ask: nothing asked about a damaged state"
        rm -f "$W"/state*.state
    fi
    # a state of a Slave that calls resload_LoadKick, resumed before it has (and with no image there)
    cp tests/whd/statekick.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o statekick.slave statekick.s >/dev/null); then
        echo "FAIL whd statekick.s: vasm"; status=1
    else
        rm -rf "$W/ks" "$W/ks0"; mkdir -p "$W/ks" "$W/ks0" "$W/home"
        python3 -I tests/whdkick.py plain "$W/ks/kick34005.A500"
        sk() { (cd "$W" && HOME="$W/home" AMI68X_WHDNODISP=1 AMI68X_WHDFAST=1 AMI68X_AUDIO=none AMI68X_WHDKEYS=60:59 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload statekick.slave "$@" 2>&1); }
        o1=$(AMI68X_KICKSTARTS="$W/ks" AMI68X_WHDSTATE=30:s sk); r1=$?
        o2=$(AMI68X_KICKSTARTS="$W/ks0" sk Resume=Yes); r2=$?
        python3 -I -c "
import struct, sys
b = open(sys.argv[1], 'rb').read(); open(sys.argv[1], 'wb').write(b[:struct.unpack('<I', b[-24:-20])[0]])" "$W/statekick.state"
        o3=$(AMI68X_KICKSTARTS="$W/ks0" sk Resume=Yes); r3=$?
        case "$o2$o3" in *"State 1 loaded"*"State 1 loaded"*) a=0 ;; *) a=1 ;; esac
        if [ $r1$r2$r3$a = 0000 ]; then echo "ok   whd statekick.s: a state from after resload_LoadKick, resumed at the start"
        else echo "FAIL whd statekick.s (exit $r1 $r2 $r3)"; echo "$o1"; echo "$o2"; echo "$o3"; status=1; fi
    fi
    # the CD32 pad: its serial protocol (POTGO, CIA-A's fire line, POTGOR), resload_ReadJoyPort
    cp tests/whd/cd32pad.s "$W"/
    if ! (cd "$W" && "$OLDPWD/ami68x" "$V/bin/vasmm68k_mot" -quiet -Fhunkexe -nosym -o cd32pad.slave cd32pad.s >/dev/null); then
        echo "FAIL whd cd32pad.s: vasm"; status=1
    else
        for k in "pad|82E0|1|0" "joystick|10|0|0" "joystick, not those buttons|10|1|143"; do
            IFS='|'; set -- $k; unset IFS
            out=$(cd "$W" && AMI68X_AUDIO=none AMI68X_WHDNODISP=1 AMI68X_WHDJOY=2:$2 AMI68X_LANG=en timeout 30 "$OLDPWD/ami68x" --whdload cd32pad.slave Custom1=$3 2>&1); rc=$?
            if [ $rc = "$4" ]; then echo "ok   whd cd32pad.s $1 (exit $rc)"
            else echo "FAIL whd cd32pad.s $1 (exit $rc, expected $4)"; echo "$out"; status=1; fi
        done
    fi
    rm -rf "$W"
fi
exit $status
