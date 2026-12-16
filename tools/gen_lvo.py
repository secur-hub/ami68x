#!/usr/bin/env python3
"""Generate src/lvo_tables.h from AmigaOS .fd files.

The .fd files describe each library's jump table: function names, their
order (offset = -(bias + 6*index)) and the registers holding the arguments.
They ship with amitools (pip install amitools); the generated header is
committed so building ami68x does not need Python.

usage: gen_lvo.py [fd_dir] > src/lvo_tables.h
"""
import os, re, sys

LIBS = [
    ("exec.library", "exec_lib.fd"),
    ("dos.library", "dos_lib.fd"),
    ("utility.library", "utility_lib.fd"),
    ("mathieeedoubbas.library", "mathieeedoubbas_lib.fd"),
    ("mathieeedoubtrans.library", "mathieeedoubtrans_lib.fd"),
    ("mathieeesingbas.library", "mathieeesingbas_lib.fd"),
    ("mathieeesingtrans.library", "mathieeesingtrans_lib.fd"),
    ("mathffp.library", "mathffp_lib.fd"),
    ("mathtrans.library", "mathtrans_lib.fd"),
    ("intuition.library", "intuition_lib.fd"),
    ("graphics.library", "graphics_lib.fd"),
    ("layers.library", "layers_lib.fd"),
    ("icon.library", "icon_lib.fd"),
    ("workbench.library", "workbench_lib.fd"),
    ("locale.library", "locale_lib.fd"),
    ("diskfont.library", "diskfont_lib.fd"),
    ("gadtools.library", "gadtools_lib.fd"),
    ("asl.library", "asl_lib.fd"),
    ("keymap.library", "keymap_lib.fd"),
    ("iffparse.library", "iffparse_lib.fd"),
    ("expansion.library", "expansion_lib.fd"),
    ("datatypes.library", "datatypes_lib.fd"),
    ("console.device", "console_lib.fd"),
    ("timer.device", "timer_lib.fd"),
    ("input.device", "input_lib.fd"),
    ("cybergraphics.library", "cybergraphics_lib.fd"),   # tools/fd: not in amitools
    ("ahi.device", "ahi_lib.fd"),
    ("audio.device", "audio_lib.fd"),
]

LOCAL_FD = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fd")

# libraries whose jump tables come from the NDK 3.2 .sfd files (tests/aminet/NDK3.2)
SFD_LIBS = [
    ("commodities.library", "commodities_lib.sfd"),
    ("rexxsyslib.library", "rexxsyslib_lib.sfd"),
    ("lowlevel.library", "lowlevel_lib.sfd"),
    ("amigaguide.library", "amigaguide_lib.sfd"),
    ("colorwheel.gadget", "colorwheel_lib.sfd"),
]
SFD_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "aminet", "NDK3.2", "SFD")


def split_args(text):
    out, depth, cur = [], 0, ""
    for ch in text:
        if ch == "(": depth += 1
        elif ch == ")": depth -= 1
        if ch == "," and depth == 0: out.append(cur); cur = ""
        else: cur += ch
    if cur.strip(): out.append(cur)
    return [a.strip() for a in out if a.strip() and a.strip() != "VOID"]


def parse_sfd(path):
    """the same (bias, [(name, "arg/REG,...")]) as parse() gives for a .fd file"""
    bias, funcs, private, skip = 30, [], False, False
    for line in open(path, encoding="latin-1"):
        line = line.strip()
        if not line or line.startswith("*"):
            continue
        if line.startswith("=="):
            kw = line[2:].split()
            if kw[0] == "bias":
                newbias = int(kw[1])
                if funcs:
                    cur = bias + 6 * len(funcs)
                    while cur < newbias:
                        funcs.append(("", "")); cur += 6
                else:
                    bias = newbias
            elif kw[0] == "reserve":
                funcs += [("", "")] * int(kw[1])
            elif kw[0] == "private":
                private = True
            elif kw[0] == "public":
                private = False
            elif kw[0] in ("varargs", "alias"):
                skip = True
            elif kw[0] == "end":
                break
            continue
        if skip:                       # a varargs/alias form shares the previous slot
            skip = False
            continue
        m = re.match(r"(.*?)(\w+)\s*\((.*)\)\s*\(([^)]*)\)\s*$", line)
        if not m:
            continue
        name, args, regs = m.group(2), m.group(3), m.group(4)
        names = [re.findall(r"\w+", a)[-1] if re.findall(r"\w+", a) else "arg" for a in split_args(args)]
        regs = [r.strip() for r in re.split(r"[,/]", regs) if r.strip()]
        spec = ",".join("%s/%s" % (a, r.upper()) for a, r in zip(names, regs))
        funcs.append(("" if private else name, spec))
    return bias, funcs


def default_fd_dir():
    try:
        import amitools
        return os.path.join(os.path.dirname(amitools.__file__), "data", "fd")
    except ImportError:
        sys.exit("amitools not installed: pass the directory with the .fd files")


def parse(path):
    bias, funcs, private = 30, [], False
    for line in open(path, encoding="latin-1"):
        line = line.strip()
        if not line or line.startswith("*"):
            continue
        if line.startswith("##"):
            kw = line[2:].split()
            if kw[0] == "bias":
                # a later ##bias skips entries: pad with reserved slots
                newbias = int(kw[1])
                if funcs:
                    cur = bias + 6 * len(funcs)
                    while cur < newbias:
                        funcs.append(("", ""))
                        cur += 6
                else:
                    bias = newbias
            elif kw[0] == "private":
                private = True
            elif kw[0] == "public":
                private = False
            elif kw[0] == "end":
                break
            continue
        m = re.match(r"(\w+)\(([^)]*)\)\(([^)]*)\)", line)
        if not m:
            continue
        name, args, regs = m.groups()
        args = [a.strip() for a in args.split(",") if a.strip()]
        regs = [r.strip() for r in re.split(r"[,/]", regs) if r.strip()]
        spec = ",".join("%s/%s" % (a, r.upper()) for a, r in zip(args, regs))
        funcs.append(("" if private else name, spec))
    return bias, funcs


def main():
    fd_dir = sys.argv[1] if len(sys.argv) > 1 else default_fd_dir()
    out = ["/* Generated by tools/gen_lvo.py from the AmigaOS .fd files. Do not edit. */",
           "#include \"lvo.h\"", ""]
    table = []
    for lib, fd in LIBS:
        path = os.path.join(LOCAL_FD, fd)      # tools/fd first: missing from amitools, or fixed
        if not os.path.exists(path):
            path = os.path.join(fd_dir, fd)
        if not os.path.exists(path):
            continue
        bias, funcs = parse(path)
        sym = re.sub(r"\W", "_", lib)
        out.append("static const lvo_fn_t fn_%s[] = {" % sym)
        for name, spec in funcs:
            out.append("    { \"%s\", \"%s\" }," % (name, spec))
        out.append("};")
        table.append('    { "%s", %d, %d, fn_%s },' % (lib, bias, len(funcs), sym))
    for lib, sfd in SFD_LIBS:
        path = os.path.join(SFD_DIR, sfd)
        if not os.path.exists(path):
            continue
        bias, funcs = parse_sfd(path)
        sym = re.sub(r"\W", "_", lib)
        out.append("static const lvo_fn_t fn_%s[] = {" % sym)
        for name, spec in funcs:
            out.append("    { \"%s\", \"%s\" }," % (name, spec))
        out.append("};")
        table.append('    { "%s", %d, %d, fn_%s },' % (lib, bias, len(funcs), sym))
    out.append("")
    out.append("const lvo_lib_t lvo_libs[] = {")
    out += table
    out.append("    { 0, 0, 0, 0 }")
    out.append("};")
    print("\n".join(out))


if __name__ == "__main__":
    main()
