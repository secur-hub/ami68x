#!/usr/bin/env python3
"""Crea un HDF con AmigaOS 3.1 installato dai TUOI dischetti, pronto per ami68x.

    tools/crea-hdf-wb31.py --adf CARTELLA_ADF [--out wb31.hdf] [opzioni]

Serve: Python 3 e ami68x (questo repository compilato, o lo zip di una
release). Nient'altro: l'Installer, l'estrazione degli archivi LhA e la copia
dei file sull'HDF li fa ami68x stesso.

I dischetti di Workbench 3.1 (Install, Workbench, Locale, Extras, Fonts,
Storage) li devi avere tu, per esempio da Amiga Forever di Cloanto: i nomi dei
file .adf non contano, lo script li riconosce dal nome del volume. AmigaOS
resta di Cloanto: l'HDF che ne esce e' per uso personale e non va distribuito.

Passi:
  1. un HDF vuoto da 128 MB (FFS), con tools/mkadf.py;
  2. l'Installer originale (in italiano), guidato da solo: ami68x ne preme i
     bottoni come faresti tu (con --interattivo lo fai tu, in una finestra);
  3. da Aminet, programmi freeware/giftware/open source, ognuno con la sua
     licenza nei suoi documenti: Directory Opus 5, NoWinED, MUI 3.8,
     SnoopDos, ToolManager 2.1, MagicMenu, MultiCX, iTidy, Annotate, LhA;
  4. le impostazioni: Workbench in italiano a 256 colori, i primi 8 di
     MagicWB (--senza-magicwb: i 4 grigi del 3.1), lo sfondo di ami68x
     (ami68x-sfondo.png; con --sfondo un'immagine tua, con --senza-sfondo il
     marmo generato qui), icone disposte, la barra di ToolManager con le
     icone dei programmi e le stesse voci nel menu Strumenti.

Poi:  ami68x -M DH0=wb31.hdf DH0:
      ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:      (icone a colori)

English: builds an HDF with AmigaOS 3.1 installed from YOUR floppy disks
(Install, Workbench, Locale, Extras, Fonts, Storage; e.g. from Cloanto's
Amiga Forever; the .adf file names do not matter). It needs Python 3 and
ami68x, which runs the original Installer by itself (--interattivo: you
press its buttons), extracts the Aminet programs listed above (Directory
Opus 5, NoWinED, MUI 3.8, SnoopDos, ToolManager 2.1, MagicMenu, MultiCX,
iTidy, Annotate, LhA; each under its own licence) and copies them to the
HDF. The Workbench is set up in Italian, with 256 colours, the first 8 from
MagicWB (--senza-magicwb: the 4 greys of 3.1) and the ami68x wallpaper
(--sfondo IMAGE for your own, --senza-sfondo for a generated marble).
AmigaOS stays Cloanto's: the resulting HDF is for personal use only and
must not be distributed.
"""
import argparse
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import urllib.request
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# volume name -> drive and the name used in messages
DISKS = [("Install3.1", "DF0", "Install"), ("Workbench3.1", "DF1", "Workbench"),
         ("Locale", "DF2", "Locale"), ("Extras3.1", "DF3", "Extras"),
         ("Fonts", "DF4", "Fonts"), ("Storage3.1", "DF5", "Storage")]

# the Installer of 3.1 in Italian, as ami68x shows it (ms after its window opens):
# "Procedi", level and options, the keymap, then "Procedi" again until the end
INSTALLER_EVENTS = [(3000, "click:70:150"), (3500, "click:115:135"), (4500, "click:115:135"),
                    (6000, "click:115:135"), (8000, "click:115:135"), (10000, "click:295:52"),
                    (11000, "click:115:135"), (15000, "click:70:150")]

AMINET = "https://aminet.net/"
PACKAGES = {                                   # name -> Aminet path
    "lha": "util/arc/lha.run",
    "Annotate": "text/edit/Annotate.lha",
    "nowined": "text/edit/nowined.lha",
    "MultiCX_148": "util/cdity/MultiCX_148.lha",
    "DOpus5_os3": "util/dopus/DOpus5_os3.lha",
    "SnoopDos": "util/moni/SnoopDos.lha",
    "MagicMenu_3.1": "util/wb/MagicMenu_3.1.lha",
    "ToolManager21a": "util/wb/ToolManager21a.lha",
    "ToolManager2_1bin": "util/wb/ToolManager2_1bin.lha",
    "iTidy": "util/wb/iTidy.lha",
    "mui38usr": "util/libs/mui38usr.lha",
}

# icon sets for -I: copied as they are (intact archives) into DH0:Icone, where
# "ami68x -M DH0=wb31.hdf -I NewIcons46.lha DH0:" finds them
ICONS = ["util/wb/NewIcons46.lha", "pix/gicon/StandardGlowIcons.lha"]

USER_STARTUP = """;BEGIN MUI
if exists sys:mui
   assign MUI: SYS:MUI
   if exists MUI:Libs
      assign add LIBS: MUI:Libs
   endif
   if exists MUI:Locale
      assign add LOCALE: MUI:Locale
   endif
   version >nil: exec.library 39
   if not warn
      if exists MUI:Docs
         if exists HELP:dummy ; do not remove
         endif                ; this entry!
         assign add HELP: MUI:Docs
      endif
   endif
endif
;END MUI
;BEGIN DOpus5
Assign DOpus5: SYS:Programmi/DOpus5
Path DOpus5:C ADD
;END DOpus5
"""

# the ToolManager bar: name, 0 CLI / 1 Workbench, command, icon (without .info)
DOCK = [("Shell", 0, "NewShell", "SYS:System/Shell"),
        ("DOpus", 1, "SYS:Programmi/DOpus5/DirectoryOpus", "SYS:Programmi/DOpus5/DirectoryOpus"),
        ("NoWinED", 1, "SYS:Programmi/NoWinED/NoWinED_OS3", "SYS:Programmi/NoWinED/NoWinED_OS3"),
        ("MultiView", 1, "SYS:Utilities/MultiView", "SYS:Utilities/MultiView"),
        ("SnoopDos", 1, "SYS:Programmi/SnoopDos/SnoopDos", "SYS:Programmi/SnoopDos/SnoopDos"),
        ("Calcolatrice", 1, "SYS:Tools/Calculator", "SYS:Tools/Calculator"),
        ("Orologio", 1, "SYS:Utilities/Clock", "SYS:Utilities/Clock")]


def say(msg):
    print(msg, flush=True)


def fail(msg):
    sys.exit("errore: " + msg)


# ---------------------------------------------------------------- ami68x

class Ami:
    def __init__(self, exe, work, show):
        self.exe, self.work, self.show = exe, work, show

    def env(self, events=None):
        e = dict(os.environ)
        e["AMI68X_AUDIO"] = "none"
        if not self.show:
            e["SDL_VIDEODRIVER"] = "dummy"
        if events:
            e["AMI68X_EVENTS"] = events
        else:
            e.pop("AMI68X_EVENTS", None)
        return e

    def run(self, args, events=None, timeout=600, check=True):
        try:
            r = subprocess.run([self.exe] + args, env=self.env(events), timeout=timeout,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            out, rc = r.stdout.decode("latin-1", "replace"), r.returncode
        except subprocess.TimeoutExpired as t:
            out, rc = (t.output or b"").decode("latin-1", "replace"), None
        if check and rc not in (0, 5):
            fail("ami68x %s: codice %s\n%s" % (" ".join(args[-3:]), rc, out[-2000:]))
        return rc, out

    def extract(self, archive, dest):
        """-X: ami68x's own LhA reader; 10 = some names the host refused"""
        rc, out = self.run(["-X", archive, dest], check=False)
        if rc not in (0, 10):
            fail("estrazione di %s non riuscita:\n%s" % (archive, out))

    def on_hdf(self, hdf, cmd, assigns=()):
        """an AmigaDOS command of the HDF's C:, with host directories assigned"""
        args = ["-n", "-M", "DH0=" + hdf]
        for name, path in assigns:
            args += ["-A", "%s=%s" % (name, path)]
        return self.run(args + cmd)


def find_ami68x(given):
    names = ["ami68x.com", "ami68x.exe", "ami68x"] if os.name == "nt" else ["ami68x"]
    cands = [given] if given else [os.path.join(ROOT, n) for n in names] + [shutil.which("ami68x")]
    for c in cands:
        if c and os.path.isfile(c):
            return os.path.abspath(c)
    fail("ami68x non trovato: compilalo (make) o indica il programma con --ami68x")


# ---------------------------------------------------------------- disks

def volume_name(path):
    try:
        with open(path, "rb") as f:
            d = f.read(901120)
    except OSError:
        return None
    if len(d) != 901120 or d[:3] != b"DOS":
        return None
    root = d[880 * 512:881 * 512]
    return root[433:433 + min(root[432], 30)].decode("latin-1")


def find_adfs(folder):
    found = {}
    for n in sorted(os.listdir(folder)):
        if n.lower().endswith(".adf"):
            v = volume_name(os.path.join(folder, n))
            if v:
                found.setdefault(v.lower(), os.path.join(folder, n))
    missing = [label for vol, _, label in DISKS if vol.lower() not in found]
    if missing:
        fail("in %s mancano i dischetti di Workbench 3.1: %s\n"
             "(servono Install3.1, Workbench3.1, Locale, Extras3.1, Fonts, Storage3.1;\n"
             " li riconosco dal nome del volume, non del file)" % (folder, ", ".join(missing)))
    return [(drive, found[vol.lower()]) for vol, drive, _ in DISKS]


# ---------------------------------------------------------------- files we write

def png(path, w, h, pixel):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(pixel(x, y))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + \
        chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(data)


def patterns(folder):
    """Marmo.png and Carta.png: soft tileable textures (sums of whole waves)"""
    rnd = random.Random(7)
    n = 128
    waves = [(rnd.randint(1, 6), rnd.randint(1, 6), rnd.random() * 6.28, rnd.random()) for _ in range(14)]
    def tex(ws, base, amp, noise):
        def px(x, y):
            v = sum(a * math.sin(2 * math.pi * (fx * x + fy * y) / n + ph) for fx, fy, ph, a in ws) / len(ws)
            v += (rnd.random() - 0.5) * noise
            return [max(0, min(255, b + int(v * amp))) for b in base]
        return px
    png(os.path.join(folder, "Marmo.png"), n, n, tex(waves, (156, 164, 178), 40, 0.12))
    png(os.path.join(folder, "Carta.png"), n, n, tex(waves[::-1], (170, 170, 165), 30, 0.10))


def iff(form, chunks):
    body = form
    for cid, data in chunks:
        body += cid + struct.pack(">I", len(data)) + data + (b"\0" if len(data) & 1 else b"")
    return b"FORM" + struct.pack(">I", len(body)) + body


def wbpattern_prefs(root, drawer):
    def ptrn(which, name):
        s = name.encode("latin-1") + b"\0"
        if len(s) & 1:
            s += b"\0"
        return (b"PTRN", b"\0" * 16 + struct.pack(">HHbbH", which, 0, 0, 0, len(s)) + s)
    return iff(b"PREF", [(b"PRHD", b"\0" * 6), ptrn(0, root), ptrn(1, drawer)])


MAGICWB = [(149, 149, 149), (0, 0, 0), (255, 255, 255), (59, 103, 162),
           (123, 123, 123), (175, 175, 175), (170, 144, 124), (255, 169, 151)]


def palette_prefs(colors):
    """Prefs/Palette: the 8 MagicWB colours, with the standard 3.1 pens"""
    pens = struct.pack(">13H", 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1, 0xFFFF).ljust(64, b"\0")
    specs = b"".join(struct.pack(">hHHH", i, r * 0x101, g * 0x101, b * 0x101)
                     for i, (r, g, b) in enumerate(colors)) + struct.pack(">h", -1)
    return iff(b"PREF", [(b"PRHD", b"\0" * 6), (b"PALT", (b"\0" * 16 + pens + pens + specs).ljust(400, b"\0"))])


def screenmode_prefs(depth):
    """Prefs/ScreenMode: PAL hires, default size, the given depth"""
    return iff(b"PREF", [(b"PRHD", b"\0" * 6),
                         (b"SCRM", b"\0" * 16 + struct.pack(">IHHHH", 0x00029000, 0xFFFF, 0xFFFF, depth, 1))])


def locale_prefs(country_file):
    """italiano, Italia: the CTRY chunk of the installed Locale/Countries/italia.country"""
    d = open(country_file, "rb").read()
    i, ctry = 12, None
    while i + 8 <= len(d):
        cid, n = d[i:i + 4], struct.unpack(">I", d[i + 4:i + 8])[0]
        if cid == b"CTRY":
            ctry = d[i + 8:i + 8 + n]
        i += 8 + n + (n & 1)
    if ctry is None:
        fail("italia.country senza CTRY")
    lcle = b"\0" * 16 + b"italia".ljust(32, b"\0") + \
        b"".join(x.ljust(30, b"\0") for x in [b"italiano"] + [b""] * 9) + struct.pack(">iI", -60, 0) + ctry
    return iff(b"PREF", [(b"PRHD", b"\0" * 6), (b"LCLE", lcle)])


def toolmanager_prefs(left):
    """ToolManager 2.1: a program, an image (its icon) and a Tools menu item each,
    and a dock with the images (format read from its TM_Demo.prefs)"""
    def s(*xs):
        return b"".join(x.encode("latin-1") + b"\0" for x in xs)
    ch = [(b"PRHD", b"\0" * 6)]
    for name, typ, cmd, icon in DOCK:
        bits, strs = 0x03, [name, cmd]                  # name, command
        if typ == 1:                                    # current dir (PROGDIR:), public screen
            bits |= 0x04 | 0x40
            strs += [cmd.rsplit("/", 1)[0], "Workbench"]
        ch.append((b"TMEX", struct.pack(">IIIIHH", bits, 0, 0, 8192, typ, 0) + s(*strs)))
    for name, _, _, icon in DOCK:
        ch.append((b"TMIM", struct.pack(">I", 3) + s(name + " immagine", icon)))
    for name, *_ in DOCK:
        ch.append((b"TMMO", struct.pack(">I", 3) + s(name, name)))
    dock = struct.pack(">IIIII", 1 | 8, 0x01, left, 14, len(DOCK)) + struct.pack(">II", 0x2049636F, 0) + \
        s("Barra", "Programmi")
    for name, *_ in DOCK:
        dock += b"\x83" + s(name, name + " immagine")
    ch.append((b"TMDO", dock + b"\0"))
    return iff(b"PREF", ch)


def icon_pos(path, x, y):
    b = bytearray(open(path, "rb").read())
    b[58:66] = struct.pack(">ii", x, y)
    open(path, "wb").write(b)


def icon_size(path):
    return struct.unpack(">hh", open(path, "rb").read()[12:16])


def drawer_window(path, x, y, w, h):
    b = bytearray(open(path, "rb").read())
    if struct.unpack(">I", b[66:70])[0]:
        b[78:86] = struct.pack(">hhhh", x, y, w, h)
        open(path, "wb").write(b)


def drawer_icon(template, dest, window=None):
    """a drawer icon of Workbench's own (the template), with the window of dest kept"""
    b = bytearray(open(template, "rb").read())
    if window and os.path.isfile(window):
        old = open(window, "rb").read()
        if struct.unpack(">I", old[66:70])[0] and len(old) >= 86:
            b[78:86] = old[78:86]
    open(dest, "wb").write(b)


# ---------------------------------------------------------------- copying

def ascii_names_only(top):
    """names the host could not write are dropped (a Latin-1 'Français', say)"""
    for root, dirs, files in os.walk(top):
        for n in dirs + files:
            if any(ord(c) > 126 for c in n) or n.strip() != n or not n.strip():
                p = os.path.join(root, n)
                shutil.rmtree(p, ignore_errors=True) if os.path.isdir(p) else os.remove(p)


def copytree(src, dst):
    shutil.copytree(src, dst, dirs_exist_ok=True)


def copyfile(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)


def stage_programs(x, st):
    """the Aminet packages (extracted in x) laid out as on the disk, in st"""
    P = os.path.join(st, "Programmi")
    os.makedirs(P, exist_ok=True)
    copytree(os.path.join(x, "Annotate", "ANNOTATE"), os.path.join(P, "Annotate"))
    os.makedirs(os.path.join(P, "SnoopDos"), exist_ok=True)
    sd = os.path.join(x, "SnoopDos")
    for n in os.listdir(sd):
        if n.lower() == "snoopdos":
            copyfile(os.path.join(sd, n), os.path.join(P, "SnoopDos", "SnoopDos"))
        elif n.startswith(("SnoopDos.", "Readme")):
            copyfile(os.path.join(sd, n), os.path.join(P, "SnoopDos", n))
    copytree(os.path.join(x, "iTidy"), os.path.join(P, "iTidy"))
    copytree(os.path.join(x, "DOpus5_os3", "DOpus5"), os.path.join(P, "DOpus5"))
    copyfile(os.path.join(x, "DOpus5_os3", "DOpus5.info"), os.path.join(P, "DOpus5.info"))
    copytree(os.path.join(x, "nowined", "NoWinED"), os.path.join(P, "NoWinED"))
    copyfile(os.path.join(x, "nowined", "NoWinED.info"), os.path.join(P, "NoWinED.info"))
    for n in os.listdir(os.path.join(P, "NoWinED")):      # the AmigaOS 3 program only
        if n.startswith(("NoWinED_AROS", "NoWinED_MOS", "NoWinED_OS4")) or n == "makefile":
            os.remove(os.path.join(P, "NoWinED", n))
    tm, tma = os.path.join(x, "ToolManager2_1bin", "ToolManager"), os.path.join(x, "ToolManager21a", "ToolManager")
    os.makedirs(os.path.join(P, "ToolManager"), exist_ok=True)
    copytree(os.path.join(tm, "Docs"), os.path.join(P, "ToolManager", "Docs"))
    for n in ("Docs.info", "ReadMe", "ReadMe.info"):
        copyfile(os.path.join(tm, n), os.path.join(P, "ToolManager", n))
    copyfile(os.path.join(tma, "README"), os.path.join(P, "ToolManager", "README.21a"))
    if os.path.isfile(os.path.join(tma, "README.info")):
        copyfile(os.path.join(tma, "README.info"), os.path.join(P, "ToolManager", "README.21a.info"))
    copyfile(os.path.join(tma, "Docs", "toolmanager.doc"), os.path.join(P, "ToolManager", "toolmanager.doc"))
    copyfile(os.path.join(x, "ToolManager2_1bin", "ToolManager.info"), os.path.join(P, "ToolManager.info"))
    copytree(os.path.join(x, "MultiCX_148", "MultiCX"), os.path.join(P, "MultiCX"))
    copyfile(os.path.join(x, "MultiCX_148", "MultiCX.info"), os.path.join(P, "MultiCX.info"))
    copytree(os.path.join(x, "MagicMenu_3.1", "MagicMenu"), os.path.join(P, "MagicMenu"))
    copyfile(os.path.join(x, "MagicMenu_3.1", "MagicMenu.info"), os.path.join(P, "MagicMenu.info"))
    # MUI 3.8 in SYS:MUI (User-Startup assigns it)
    copytree(os.path.join(x, "mui38usr", "MUI"), os.path.join(st, "MUI"))
    # system parts
    copyfile(os.path.join(x, "lha", "lha_68k"), os.path.join(st, "C", "LhA"))
    for n in os.listdir(os.path.join(tma, "Libs")):
        copyfile(os.path.join(tma, "Libs", n), os.path.join(st, "Libs", n))
    copyfile(os.path.join(tma, "L", "WBStart-Handler"), os.path.join(st, "L", "WBStart-Handler"))
    for n in ("ToolManager", "ToolManager.info"):
        copyfile(os.path.join(tm, "WBStartup", n), os.path.join(st, "WBStartup", n))
        copyfile(os.path.join(tm, "Prefs", n), os.path.join(st, "Prefs", n))
    cat = os.path.join(st, "Locale", "Catalogs", "italiano")
    for src in (os.path.join(tm, "Locale", "Catalogs", "italiano"),
                os.path.join(x, "MagicMenu_3.1", "MagicMenu", "Catalogs", "italiano")):
        if os.path.isdir(src):
            copytree(src, cat)
    mm = os.path.join(x, "MagicMenu_3.1", "MagicMenu")
    copyfile(os.path.join(mm, "Prefs", "MagicMenuPrefs"), os.path.join(st, "Prefs", "MagicMenuPrefs"))
    copyfile(os.path.join(mm, "Icons", "MagicWB", "MagicMenuPrefs.info"), os.path.join(st, "Prefs", "MagicMenuPrefs.info"))
    mc = os.path.join(x, "MultiCX_148", "MultiCX")
    copyfile(os.path.join(mc, "MultiCX_OS3"), os.path.join(st, "Tools", "Commodities", "MultiCX"))
    copyfile(os.path.join(mc, "MultiCX_OS3.info"), os.path.join(st, "Tools", "Commodities", "MultiCX.info"))
    ascii_names_only(st)


def layout(st, wb):
    """drawer icons and positions; wb holds icons read from the installed disk"""
    util = os.path.join(wb, "Utilities.info")
    P = os.path.join(st, "Programmi")
    drawer_icon(util, os.path.join(st, "Programmi.info"))
    for n in ("Annotate", "SnoopDos", "iTidy"):
        drawer_icon(util, os.path.join(P, n + ".info"))
    drawer_icon(os.path.join(P, "Annotate.info"), os.path.join(P, "MultiCX.info"), os.path.join(P, "MultiCX.info"))
    # Programmi: the programs with colour icons of their own in a row, the drawers below
    rows = [["DOpus5", "NoWinED", "MagicMenu"], ["Annotate", "iTidy", "MultiCX", "SnoopDos", "ToolManager"]]
    for r, names in enumerate(rows):
        for c, n in enumerate(names):
            f = os.path.join(P, n + ".info")
            w, h = icon_size(f)
            icon_pos(f, 10 + c * 100 + (90 - w) // 2, 6 + (64 - h) if r == 0 else 104)
    drawer_window(os.path.join(st, "Programmi.info"), 70, 40, 530, 160)
    # the disk's window: two rows of drawers
    drawer_icon(os.path.join(wb, "Tools.info"), os.path.join(st, "MUI.info"))
    pos = {"Prefs": (12, 4), "Utilities": (98, 4), "System": (184, 4), "Devs": (270, 4), "Expansion": (356, 4),
           "Programmi": (12, 66), "Tools": (98, 66), "WBStartup": (184, 66), "Storage": (270, 66), "MUI": (356, 66)}
    for n, (x, y) in pos.items():
        f = os.path.join(st, n + ".info")
        if not os.path.isfile(f):
            if not os.path.isfile(os.path.join(wb, n + ".info")):
                continue
            shutil.copyfile(os.path.join(wb, n + ".info"), f)
        icon_pos(f, x, y)
    drawer_window(os.path.join(st, "MUI.info"), 120, 60, 360, 150)
    shutil.copyfile(os.path.join(wb, "Disk.info"), os.path.join(st, "Disk.info"))
    drawer_window(os.path.join(st, "Disk.info"), 28, 29, 450, 150)


# ---------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--adf", required=True, help="cartella con gli ADF di Workbench 3.1")
    ap.add_argument("--out", default="wb31.hdf", help="l'HDF da creare (default wb31.hdf)")
    ap.add_argument("--ami68x", help="il programma ami68x (default: quello di questo repository)")
    ap.add_argument("--lavoro", default="crea-hdf-lavoro",
                    help="cartella per gli scaricamenti e i file intermedi (default crea-hdf-lavoro)")
    ap.add_argument("--sfondo", help="un'immagine per lo sfondo del Workbench (PNG, GIF, BMP o IFF ILBM;\n"
                    "larga 640 o piu' riempie la finestra del Workbench, scalata;\n"
                    "di default ami68x-sfondo.png, accanto ad ami68x o in dist/logo)")
    ap.add_argument("--senza-magicwb", action="store_true",
                    help="tiene i 4 colori grigi del Workbench 3.1 invece della palette MagicWB")
    ap.add_argument("--senza-sfondo", action="store_true",
                    help="niente immagine: lo sfondo e' il marmo generato")
    ap.add_argument("--interattivo", action="store_true",
                    help="l'Installer in una finestra: i bottoni li premi tu")
    ap.add_argument("--lento", type=float, default=1.0,
                    help="moltiplica i tempi dei clic sull'Installer (un computer lento: 2 o 3)")
    ap.add_argument("--senza-icone", action="store_true",
                    help="non mettere in DH0:Icone i set di icone NewIcons e GlowIcons per -I")
    ap.add_argument("--solo-installazione", action="store_true", help="solo Workbench, senza i programmi")
    ap.add_argument("--sovrascrivi", action="store_true", help="sostituisci l'HDF se esiste")
    a = ap.parse_args()

    ami = Ami(find_ami68x(a.ami68x), os.path.abspath(a.lavoro), a.interattivo)
    out = os.path.abspath(a.out)
    if os.path.exists(out) and not a.sovrascrivi:
        fail("%s esiste gia' (usa --sovrascrivi)" % out)
    adfs = find_adfs(a.adf)
    work = ami.work
    os.makedirs(work, exist_ok=True)

    say("1/4  HDF vuoto da 128 MB: " + out)
    subprocess.run([sys.executable, os.path.join(HERE, "mkadf.py"), out, "-n", "Workbench", "--intl",
                    "--size", str(128 * 1024 * 1024)], check=True, stdout=subprocess.DEVNULL)

    say("2/4  Installer di AmigaOS 3.1 dai tuoi dischetti" + (" (premi tu i bottoni)" if a.interattivo else ""))
    mounts = []
    for drive, path in adfs:
        mounts += ["-M", "%s=%s" % (drive, os.path.abspath(path))]
    args = ["-n", "-w"] + mounts + ["-M", "DH0=" + out, "DF0:Installer", "DF0:Install/Italiano"]
    if a.interattivo:
        say("     rispondi alle domande dell'Installer (le scelte proposte vanno bene) e,\n"
            "     quando ha finito e chiede di riavviare, chiudi la sua finestra")
        ami.run(args, timeout=None, check=False)
    else:
        ev = ";".join("%d:%s" % (int(t * a.lento), e) for t, e in INSTALLER_EVENTS)
        ami.run(args, events=ev, timeout=int(30 * a.lento) + 15, check=False)
    wb = os.path.join(work, "dal-disco")
    shutil.rmtree(wb, ignore_errors=True)
    os.makedirs(wb)
    ami.on_hdf(out, ["DH0:C/Copy", "DH0:S/Startup-Sequence", "DH0:#?.info", "DH0:Locale/Countries/italia.country",
                     "TO", "W:", "QUIET"], [("W", wb)])
    if not os.path.isfile(os.path.join(wb, "Startup-Sequence")):
        fail("l'Installer non ha finito: riprova con --lento 3, o con --interattivo")

    st = os.path.join(work, "disco")
    shutil.rmtree(st, ignore_errors=True)
    for d in ("C", "L", "Libs", "S", "WBStartup", "Prefs/Env-Archive/Sys", "Prefs/Patterns", "Tools/Commodities"):
        os.makedirs(os.path.join(st, d), exist_ok=True)

    if not a.solo_installazione:
        say("3/4  programmi da Aminet")
        dl, x = os.path.join(work, "aminet"), os.path.join(work, "estratti")
        os.makedirs(dl, exist_ok=True)
        shutil.rmtree(x, ignore_errors=True)
        def fetch(path):
            f = os.path.join(dl, os.path.basename(path))
            if not os.path.isfile(f):
                say("     " + AMINET + path)
                req = urllib.request.Request(AMINET + path, headers={"User-Agent": "ami68x-crea-hdf"})
                with urllib.request.urlopen(req, timeout=300) as r, open(f + ".part", "wb") as o:
                    shutil.copyfileobj(r, o)
                os.replace(f + ".part", f)
            return f
        for name, path in PACKAGES.items():
            ami.extract(fetch(path), os.path.join(x, name))
        if not a.senza_icone:
            os.makedirs(os.path.join(st, "Icone"), exist_ok=True)
            for path in ICONS:
                copyfile(fetch(path), os.path.join(st, "Icone", os.path.basename(path)))
        stage_programs(x, st)
        with open(os.path.join(st, "S", "User-Startup"), "w", newline="\n") as f:
            f.write(USER_STARTUP)
        open(os.path.join(st, "Prefs", "Env-Archive", "ToolManager.prefs"), "wb").write(toolmanager_prefs(120))
        layout(st, wb)

    say("4/4  impostazioni: italiano, sfondi, workbench.library")
    open(os.path.join(st, "Prefs", "Env-Archive", "Sys", "locale.prefs"), "wb").write(
        locale_prefs(os.path.join(wb, "italia.country")))
    if not a.senza_magicwb:
        open(os.path.join(st, "Prefs", "Env-Archive", "Sys", "palette.prefs"), "wb").write(palette_prefs(MAGICWB))
        # 256 colours: the 8 of MagicWB, the rest free for the programs' images
        open(os.path.join(st, "Prefs", "Env-Archive", "Sys", "screenmode.prefs"), "wb").write(screenmode_prefs(8))
    pat = os.path.join(st, "Prefs", "Patterns")
    patterns(pat)
    root = "SYS:Prefs/Patterns/Marmo.png"
    if not a.sfondo and not a.senza_sfondo:
        for c in (os.path.join(ROOT, "ami68x-sfondo.png"),
                  os.path.join(ROOT, "dist", "logo", "ami68x-sfondo.png")):
            if os.path.isfile(c):
                a.sfondo = c
                break
    if a.sfondo:
        head = open(a.sfondo, "rb").read(12)
        kinds = {b"\x89PNG": ".png", b"GIF8": ".gif", b"FORM": ".iff"}
        ext = kinds.get(head[:4]) or (".bmp" if head[:2] == b"BM" else None)
        if not ext:
            fail("%s: lo sfondo dev'essere PNG, GIF, BMP o IFF ILBM" % a.sfondo)
        shutil.copyfile(a.sfondo, os.path.join(pat, "Sfondo" + ext))
        root = "SYS:Prefs/Patterns/Sfondo" + ext
    open(os.path.join(st, "Prefs", "Env-Archive", "Sys", "wbpattern.prefs"), "wb").write(
        wbpattern_prefs(root, "SYS:Prefs/Patterns/Carta.png"))
    wbl = os.path.join(ROOT, "libs", "workbench.library")
    if os.path.isfile(wbl):
        copyfile(wbl, os.path.join(st, "Libs", "workbench.library"))

    ami.on_hdf(out, ["DH0:C/Copy", "STAGE:", "DH0:", "ALL", "CLONE", "QUIET"], [("STAGE", st)])
    say("\nfatto: %s\n\n  %s -M DH0=%s DH0:\n" % (out, os.path.basename(ami.exe), a.out))
    if not a.solo_installazione and not a.senza_icone:
        say("  con le icone a colori: %s -M DH0=%s -I StandardGlowIcons.lha DH0:\n"
            "                      o: %s -M DH0=%s -I NewIcons46.lha DH0:\n" % (os.path.basename(ami.exe), a.out, os.path.basename(ami.exe), a.out))


if __name__ == "__main__":
    main()
