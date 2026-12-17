#!/usr/bin/env python3
# Writes the icon of an installed WHDLoad game, for tests/run_whd.sh: a
# project (WBPROJECT) .info with a 16x8 image of 2 planes, the default tool
# and the tool types given.
#   whdicon.py <out.info> <default tool> [tool type...]
import struct
import sys


def main():
    out, tool, tts = sys.argv[1], sys.argv[2], sys.argv[3:]
    w, h, d = 16, 8, 2
    planes = bytes((0xAA if (i // 2) % 2 else 0x55) for i in range((w + 15) // 16 * 2 * h * d))
    gadget = struct.pack(">IhhhhHHHIIIIIHI",
                         0, 0, 0, w, h + 1,       # NextGadget, LeftEdge, TopEdge, Width, Height
                         5, 3, 1,                 # Flags (GADGIMAGE|GADGHCOMP), Activation, GadgetType
                         1, 0, 0, 0, 0,           # GadgetRender (present), SelectRender, GadgetText, MutualExclude, SpecialInfo
                         0, 0)                    # GadgetID, UserData
    assert len(gadget) == 44
    dobj = struct.pack(">HH", 0xE310, 1) + gadget + struct.pack(">BBIIiiIII",
                                                                 4, 0,          # do_Type WBPROJECT, padding
                                                                 1, 1 if tts else 0,   # DefaultTool, ToolTypes (present)
                                                                 -0x80000000, -0x80000000,   # NO_ICON_POSITION
                                                                 0, 0, 4096)    # DrawerData, ToolWindow, StackSize
    assert len(dobj) == 78
    image = struct.pack(">hhhhhIBBI", 0, 0, w, h, d, 1, 3, 0, 0) + planes
    body = dobj + image

    def s(t):
        b = t.encode("latin-1") + b"\0"
        return struct.pack(">I", len(b)) + b

    body += s(tool)
    if tts:
        body += struct.pack(">I", 4 * (len(tts) + 1)) + b"".join(s(t) for t in tts)
    with open(out, "wb") as f:
        f.write(body)


if __name__ == "__main__":
    main()
