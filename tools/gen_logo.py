#!/usr/bin/env python3
"""From the ami68x logo (dist/logo/ami68x-512.png) make:
  dist/logo/ami68x.png      256x256, for the README
  dist/windows/ami68x.ico   the icon of ami68x.exe (16 to 256 pixels)
  src/app_icon.inc          48x48 RGBA, the icon of the host windows (SDL)
usage: tools/gen_logo.py [logo.png]
"""
import sys
from PIL import Image

src = sys.argv[1] if len(sys.argv) > 1 else "dist/logo/ami68x-512.png"
im = Image.open(src).convert("RGBA")
im.resize((256, 256), Image.LANCZOS).save("dist/logo/ami68x.png", optimize=True)
im.save("dist/windows/ami68x.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
s = im.resize((48, 48), Image.LANCZOS)
b = s.tobytes()
px = [tuple(b[i:i + 4]) for i in range(0, len(b), 4)]
with open("src/app_icon.inc", "w") as f:
    f.write("/* the ami68x logo, 48x48 RGBA (0xAARRGGBB), made by tools/gen_logo.py:\n"
            " * the icon of the host windows */\n")
    f.write("static const uint32_t app_icon[48 * 48] = {\n")
    for i in range(0, len(px), 8):
        f.write("    " + ", ".join("0x%02x%02x%02x%02x" % (a, r, g, b) for r, g, b, a in px[i:i + 8]) + ",\n")
    f.write("};\n")
