#!/usr/bin/env python3
"""ultra-shaders.py - the passes of the "Ultra" filter (src/ultra/*.hlsl) compiled
into src/ultra/ultra_d3d11.inc, which gpu_d3d11.c includes. Runs on Windows only
(d3dcompiler_47.dll, part of the system): run it after every change to the
.hlsl files and commit the .inc, since the Windows build is made on Linux."""
import ctypes as C, os, sys

D = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src', 'ultra')
VS = """float4 main(uint i:SV_VertexID):SV_Position { float2 u=float2((i<<1)&2,i&2); return float4(u*float2(2,-2)+float2(-1,1),0,1); }"""
PASSES = [('vs', None, 'main', 'vs_5_0', {})]
PASSES += [(n, 'colour.hlsl', n, 'ps_5_0', {}) for n in
           ('pFeat', 'pDith', 'pMelt', 'qDeaa', 'qSteps', 'qFlat', 'pBand', 'qSoft', 'qMask', 'qOne', 'pLinear')]
PASSES += [('c%d' % k, 'contour.hlsl', 'main', 'ps_5_0', dict(PASS=k, **({'HALF': 1} if k == 9 else {}))) for k in (1, 3, 4, 5, 6, 7, 8, 9)]

U, P = C.c_uint32, C.c_void_p
dll = C.WinDLL('d3dcompiler_47')
dll.D3DCompile.argtypes = [C.c_char_p, C.c_size_t, C.c_char_p, P, P, C.c_char_p, C.c_char_p, U, U, P, P]
dll.D3DStripShader.argtypes = [C.c_char_p, C.c_size_t, U, P]


def blob(b):
    vt = C.cast(b, C.POINTER(C.POINTER(P)))[0]
    p = C.WINFUNCTYPE(P, P)(vt[3])(b)
    n = C.WINFUNCTYPE(C.c_size_t, P)(vt[4])(b)
    s = C.string_at(p, n)
    C.WINFUNCTYPE(C.c_ulong, P)(vt[2])(b)
    return s


def comp(text, entry, target, defines):
    m = (C.c_char_p * (2 * len(defines) + 2))()
    for i, (k, v) in enumerate(defines.items()):
        m[2 * i], m[2 * i + 1] = k.encode(), str(v).encode()
    code, err = P(), P()
    r = dll.D3DCompile(text, len(text), b'ultra', m, None, entry.encode(), target.encode(), 1 << 15, 0, C.byref(code), C.byref(err))
    if r < 0:
        sys.exit(blob(err).decode(errors='replace') if err else hex(r & 0xffffffff))
    b = blob(code)
    out = P()
    return blob(out) if dll.D3DStripShader(b, len(b), 7, C.byref(out)) >= 0 else b    # no reflection, no debug


def main():
    rd = lambda n: open(os.path.join(D, n), encoding='utf-8').read()
    out = ['/* made by tools/ultra-shaders.py from common.hlsl, colour.hlsl and contour.hlsl: do not edit */']
    tot = 0
    for name, f, entry, target, defs in PASSES:
        b = comp((rd('common.hlsl') + rd(f) if f else VS).encode(), entry, target, defs)
        b += bytes(-len(b) % 4)
        w = [int.from_bytes(b[i:i + 4], 'little') for i in range(0, len(b), 4)]
        out.append('static const uint32_t sh_%s[%d] = {' % (name, len(w)))
        out += [','.join('0x%x' % x for x in w[i:i + 14]) + ',' for i in range(0, len(w), 14)]
        out.append('};')
        tot += len(b)
        print('%-8s %6d' % (name, len(b)), flush=True)
    open(os.path.join(D, 'ultra_d3d11.inc'), 'w', newline='\n').write('\n'.join(out) + '\n')
    print('total', tot)


main()
