"""WHDLoad Slaves built here and checked with ami68x --whdinfo (see run_whd.sh).

Each case is a hunk file written byte by byte from the structure in WHDLoad's
autodoc and whdload.i, the expected exit code (0 valid, 5 valid but for a
newer WHDLoad, 10 refused) and text the output must contain.
"""
import os
import struct
import subprocess
import sys
import tempfile

AMI = sys.argv[1]
HUNK_HEADER, HUNK_CODE, HUNK_DATA, HUNK_END = 0x3F3, 0x3E9, 0x3EA, 0x3F2
HUNK_RELOC32, HUNK_SYMBOL, HUNK_DEBUG, HUNK_RELOC32SHORT = 0x3EC, 0x3F0, 0x3F1, 0x3FC
SIZES = [(4, 30), (8, 32), (10, 36), (16, 42), (17, 50), (20, 52)]


def L(*v):
    return b"".join(struct.pack(">I", x & 0xFFFFFFFF) for x in v)


def hdr_size(ver):
    for limit, size in SIZES:
        if ver < limit:
            return size
    return 54


class Slave:
    """the WHDLoadSlave structure, its strings after it, then some code"""

    def __init__(self, version=19, **kw):
        self.f = dict(security=0x70FF4E75, id=b"WHDLOADS", version=version, flags=0,
                      basemem=0x80000, execinstall=0, gameloader=None, keydebug=0, keyexit=0x59,
                      expmem=0, kicksize=0, kickcrc=0, strings={}, tail=b"", raw={})
        self.f.update(kw)

    def code(self):
        f = self.f
        ver = f["version"]
        hs = min(hdr_size(ver), 54)
        body = bytearray(hs)
        extra = bytearray()
        rptr = {}
        for name, val in f["strings"].items():         # strings and tables after the structure
            if len(extra) & 1:
                extra += b"\0"
            rptr[name] = hs + len(extra)
            extra += val
        if len(extra) & 1:
            extra += b"\0"
        loader = hs + len(extra)
        extra += b"\x4e\x75" + f["tail"]                # rts: the "game loader"
        while len(extra) % 4 != (4 - hs % 4) % 4:
            extra += b"\0"
        struct.pack_into(">I8sHHII", body, 0, f["security"], f["id"], ver & 0xFFFF, f["flags"],
                         f["basemem"] & 0xFFFFFFFF, f["execinstall"])
        gl = f["gameloader"] if f["gameloader"] is not None else loader
        struct.pack_into(">HHH", body, 24, gl, rptr.get("currentdir", 0), rptr.get("dontcache", 0))
        if ver >= 4:
            body[30], body[31] = f["keydebug"], f["keyexit"]
        if ver >= 8:
            struct.pack_into(">I", body, 32, f["expmem"] & 0xFFFFFFFF)
        if ver >= 10:
            struct.pack_into(">HHH", body, 36, rptr.get("name", 0), rptr.get("copy", 0), rptr.get("info", 0))
        if ver >= 16:
            struct.pack_into(">HIH", body, 42, rptr.get("kickname", 0), f["kicksize"], f["kickcrc"])
        if ver >= 17:
            struct.pack_into(">H", body, 50, rptr.get("config", 0))
        if ver >= 20:
            struct.pack_into(">H", body, 52, rptr.get("memconfig", 0))
        for off, val in f["raw"].items():               # deliberate damage
            body[off:off + len(val)] = val
        return bytes(body + extra)


def hunkfile(code, header=None, after=b"", end=True, size=None, first=HUNK_CODE):
    n = len(code) // 4
    h = header if header is not None else L(HUNK_HEADER, 0, 1, 0, 0, n if size is None else size)
    return h + L(first, n) + code + after + (L(HUNK_END) if end else b"")


def kicktable(*pairs):
    """CRC16, RPTR name ... 0: the names follow the table, offsets fixed up later"""
    return pairs


FULL = Slave(20, flags=0x2402, basemem=0xA0000, keyexit=0x5D, expmem=-0x100000, kicksize=0x80000, kickcrc=0x9FF5,
             strings=dict(currentdir=b"data\0", name=b"Gioco di prova\0", copy=b"2026 ami68x\0",
                          info=b"riga uno\nriga due\xffriga tre\0", kickname=b"40068.a1200\0",
                          config=b"BW;C1:B:Salta l'intro;C2:L:Livello:1,2,3;C3:X:Vite:0;C3:X:Tempo:1;C5:M:Difficolta:Facile,Media,Dura:0-1\0",
                          memconfig=L(0x80000, 0x100000, 0x100000, 0, 0)))


def kick_table_slave(table_entries, kicksize=0x80000):
    """a v20 Slave with ws_kickcrc -1 and a table of (crc, name) at ws_kickname"""
    names = b""
    s = Slave(20, kicksize=kicksize, kickcrc=0xFFFF, strings=dict(kickname=b""))
    hs = 54
    tab_len = 4 * len(table_entries) + 2
    tab = bytearray()
    base_names = hs + tab_len + (tab_len & 1)
    for crc, nm in table_entries:
        tab += struct.pack(">HH", crc, base_names + len(names) if nm is not None else 0xFFF0)
        names += (nm or b"") + b"\0"
    tab += b"\0\0"
    if len(tab) & 1:
        tab += b"\0"
    s.f["strings"] = dict(kickname=bytes(tab) + names)
    return s


CASES = []


def case(name, data, rc, *want):
    CASES.append((name, data, rc, want))


# ---- valid Slaves ----
for v in (1, 3, 4, 8, 10, 16, 17, 19, 20):
    case("valid version %d" % v, hunkfile(Slave(v).code()), 0, "ws_Version    %d" % v)
case("full version 20", hunkfile(FULL.code()), 0,
     "BaseMem       $A0000 (640 KB)", "CurrentDir    data", "keyexit       $5D (Num *)", "ExpMem        $100000 (1 MB), optional",
     "name          Gioco di prova", "copy          2026 ami68x", "riga due", "riga tre",
     "Kickstart     40068.a1200 (CRC16 $9FF5", "ws_Flags      $2402 (NoError EmulPriv Examine)",
     "MemConfig     BaseMem $80000 (512 KB), ExpMem $100000 (1 MB)", "BaseMem $100000 (1 MB), ExpMem -")
case("Kickstart table", hunkfile(kick_table_slave([(0x9FF5, b"40068.a1200"), (0x75D3, b"40068.a4000")]).code()), 0,
     "Kickstart     40068.a1200 (CRC16 $9FF5", "40068.a4000 (CRC16 $75D3")
case("newer WHDLoad (21)", hunkfile(Slave(21).code()), 5, "asks for WHDLoad 21")
code = Slave(19).code()
case("symbol, debug and empty relocation hunks",
     hunkfile(code, after=L(HUNK_RELOC32, 0) + L(HUNK_SYMBOL, 1) + b"abc\0" + L(0x10, 0) + L(HUNK_DEBUG, 2, 1, 2)), 0)
case("hunk name before the code", L(HUNK_HEADER, 0, 1, 0, 0, len(code) // 4) + L(0x3E8, 1) + b"slv\0"
     + L(HUNK_CODE, len(code) // 4) + code + L(HUNK_END), 0)
case("BSS tail in the hunk size", hunkfile(code, size=len(code) // 4 + 8), 0, "%d allocated" % (len(code) + 32))
case("memory attributes in an extra long", L(HUNK_HEADER, 0, 1, 0, 0, 0xC0000000 | len(code) // 4, 7)
     + L(HUNK_CODE, len(code) // 4) + code + L(HUNK_END), 0)
case("no HUNK_END", hunkfile(code, end=False), 0, "HUNK_END is missing")
case("padding after HUNK_END", hunkfile(code) + L(0, 0), 0)
case("wrong ws_Security", hunkfile(Slave(19, security=0x4E714E75).code()), 0, "ws_Security is not")
case("bad ws_config", hunkfile(Slave(17, strings=dict(config=b"C1:Q:Boh\0")).code()), 0, "ws_config is malformed")
case("ws_config option twice", hunkfile(Slave(17, strings=dict(config=b"C1:B:Uno;C1:B:Due\0")).code()), 0,
     "option C1 appears more than once")
case("ws_config Multi too many labels",
     hunkfile(Slave(17, strings=dict(config=b"C1:M:Cosa:a,b,c,d,e:0-1\0")).code()), 0, "ws_config is malformed")
case("ws_config trailing ;", hunkfile(Slave(17, strings=dict(config=b"BW;C1:B:Intro;\0")).code()), 0)
case("key release as exit key", hunkfile(Slave(19, keyexit=0xD9).code()), 0, "ws_keyexit $D9")
case("Italian messages", hunkfile(Slave(19, basemem=0x1000).code()), 10, "Slave non valido", "ws_BaseMemSize $1000 non valido")

# ---- refused ----
case("empty file", b"", 10, "not an AmigaDOS executable")
case("not a hunk file", b"PK\3\4" + bytes(60), 10, "not an AmigaDOS executable")
case("truncated header", L(HUNK_HEADER, 0, 1), 10, "the file ends too early")
case("truncated code", hunkfile(code)[:40], 10, "the file ends too early")
case("resident library names", L(HUNK_HEADER, 1) + b"xyz\0" + L(0, 1, 0, 0, len(code) // 4) + L(HUNK_CODE, len(code) // 4) + code + L(HUNK_END),
     10, "resident library names")
case("two hunks", L(HUNK_HEADER, 0, 2, 0, 1, len(code) // 4, 1) + L(HUNK_CODE, len(code) // 4) + code + L(HUNK_END), 10, "one hunk only")
case("second hunk after HUNK_END", hunkfile(code) + L(HUNK_CODE, 1, 0, HUNK_END), 10, "data after HUNK_END")
case("data hunk", hunkfile(code, first=HUNK_DATA), 10, "must be a code hunk")
case("relocations", hunkfile(code, after=L(HUNK_RELOC32, 1, 0, 4, 0)), 10, "relocations")
case("short relocations", hunkfile(code, after=L(HUNK_RELOC32SHORT) + struct.pack(">HHHH", 1, 0, 4, 0)), 10, "relocations")
case("unknown hunk type", hunkfile(code, after=L(0x3FF, 0)), 10, "unknown hunk type $3FF")
case("code larger than its size", hunkfile(code, size=2), 10, "larger than its declared size")
case("huge hunk size", L(HUNK_HEADER, 0, 1, 0, 0, 0x3FFFFFFF), 10, "hunk too large")
case("no WHDLOADS", hunkfile(Slave(19, id=b"WHDLOADX").code()), 10, "no \"WHDLOADS\" identifier")
case("too short for any structure", hunkfile(Slave(19).code()[:24]), 10, "too short for the WHDLoadSlave structure")
case("ws_Version 0", hunkfile(Slave(0).code()), 10, "ws_Version is 0")
case("too short for its version", hunkfile(Slave(19).code()[:40]), 10, "too short (40 bytes) for the version 19 structure")
for bm in (0, 0x1000, 0x2800, 0x201000, 0xFFFFF000):
    case("BaseMem $%X" % bm, hunkfile(Slave(19, basemem=bm).code()), 10, "ws_BaseMemSize $%X is not valid" % bm)
case("BaseMem $2000 (the minimum)", hunkfile(Slave(19, basemem=0x2000).code()), 0)
case("BaseMem $200000 (the maximum)", hunkfile(Slave(19, basemem=0x200000).code()), 0)
case("ws_ExecInstall", hunkfile(Slave(19, execinstall=1).code()), 10, "ws_ExecInstall must be 0")
for gl in (0, 3, 20, 0x7FFE):
    case("ws_GameLoader $%X" % gl, hunkfile(Slave(19, gameloader=gl).code()), 10, "ws_GameLoader ($%X)" % gl)
for d in (b"DH0:giochi", b"/assoluto", b"../fuori", b"dati/../..", b"a//b", b".."):
    case("ws_CurrentDir %s" % d.decode(), hunkfile(Slave(19, strings=dict(currentdir=d + b"\0")).code()), 10,
         "must be a relative path")
case("string outside the Slave", hunkfile(Slave(19, raw={26: b"\x7f\xf0"}).code()), 10, "ws_CurrentDir ($7FF0) is not a 0-terminated string")
bad = Slave(10, tail=b"xx")                               # ws_name pointing at the last bytes, no 0 after them
c = bad.code()
c = c[:36] + struct.pack(">H", len(c) - 2) + c[38:]
c = c[:-2] + b"ab"
case("string without its 0", hunkfile(c), 10, "ws_name")
for e in (0x800, 0x20000000, -0x20000000):
    case("ExpMem %X" % (e & 0xFFFFFFFF), hunkfile(Slave(19, expmem=e).code()), 10, "ws_ExpMem $%X is not valid" % (e & 0xFFFFFFFF))
case("Kickstart name with a path", hunkfile(Slave(16, kicksize=0x40000, kickcrc=0xF9E3, strings=dict(kickname=b"DEVS:Kickstarts/kick34005.A500\0")).code()),
     10, "must not contain a path")
case("Kickstart size 0", hunkfile(Slave(16, kicksize=0, kickcrc=0xF9E3, strings=dict(kickname=b"34005.a500\0")).code()), 10,
     "ws_kicksize $0 is not the size")
case("empty Kickstart table", hunkfile(kick_table_slave([]).code()), 10, "the Kickstart table is empty")
case("Kickstart table, bad name", hunkfile(kick_table_slave([(0x9FF5, None)]).code()), 10, "a name in the Kickstart table")
case("Kickstart table outside the Slave", hunkfile(Slave(16, kicksize=0x80000, kickcrc=0xFFFF, raw={42: b"\x7f\xf0"}).code()), 10,
     "the Kickstart table ($7FF0) runs out")
case("MemConfig with a bad BaseMem", hunkfile(Slave(20, strings=dict(memconfig=L(0x80800, 0, 0))).code()), 10,
     "configuration 1 ($80800, $0) is not valid")
case("MemConfig without its end", hunkfile(Slave(20, raw={52: b"\x7f\xf8"}).code()), 10, "ws_MemConfig ($7FF8) runs out")

status = 0
with tempfile.TemporaryDirectory() as d:
    for name, data, rc, want in CASES:
        p = os.path.join(d, "prova.slave")
        with open(p, "wb") as f:
            f.write(data)
        env = dict(os.environ, AMI68X_LANG="it" if name == "Italian messages" else "en")
        r = subprocess.run([AMI, "--whdinfo", p], capture_output=True, text=True, errors="replace", env=env, timeout=20)
        out = r.stdout + r.stderr
        missing = [w for w in want if w not in out]
        if r.returncode != rc or missing:
            status = 1
            print("FAIL whd %s: exit %d (expected %d)%s" % (name, r.returncode, rc,
                  ", missing: " + "; ".join(missing) if missing else ""))
            print("  " + out.strip().replace("\n", "\n  "))
        else:
            print("ok   whd %s" % name)
    r = subprocess.run([AMI, "--whdinfo", os.path.join(d, "non-esiste.slave")], capture_output=True, text=True,
                       env=dict(os.environ, AMI68X_LANG="en"))
    if r.returncode != 20 or "cannot open" not in r.stderr:
        status = 1
        print("FAIL whd missing file: exit %d" % r.returncode)
    else:
        print("ok   whd missing file")
sys.exit(status)
