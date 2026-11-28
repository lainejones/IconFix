#!/usr/bin/env python3
"""Stage the IconFix release layout in out/release.

    ./build.sh                  # (in WSL) builds out/IconFix and out/IconFix.info
    python tools/mkpkg.py

out/release/
    IconFix.readme              Aminet readme (goes beside the archive)
    IconFix.info                drawer icon
    IconFix/IconFix(.info)      the program
    IconFix/ReadMe(.info)       README.md as plain text, opens in MultiView
    IconFix/LICENSE

Pack it with LhA on an Amiga (see tools/pack.ps1) so protection bits survive.
The drawer and ReadMe icons are classic 4-colour planar icons drawn here.
"""
import os
import re
import shutil
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REL = os.path.join(ROOT, "out", "release")
NO_POS = 0x80000000                 # NO_ICON_POSITION, packed unsigned


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = [[0] * w for _ in range(h)]

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                if 0 <= x < self.w and 0 <= y < self.h:
                    self.px[y][x] = c

    def frame(self, x0, y0, x1, y1, c):
        self.rect(x0, y0, x1, y0, c); self.rect(x0, y1, x1, y1, c)
        self.rect(x0, y0, x0, y1, c); self.rect(x1, y0, x1, y1, c)

    def planes(self, depth=2):
        rb = ((self.w + 15) // 16) * 2
        out = b""
        for p in range(depth):
            for y in range(self.h):
                row = bytearray(rb)
                for x in range(self.w):
                    if self.px[y][x] & (1 << p):
                        row[x >> 3] |= 0x80 >> (x & 7)
                out += bytes(row)
        return out


def drawer_picture():
    c = Canvas(44, 22)
    c.rect(4, 4, 41, 21, 1)                 # shadow
    c.rect(2, 2, 14, 5, 3)                  # tab
    c.frame(2, 2, 14, 5, 1)
    c.rect(2, 5, 39, 19, 3)                 # folder body
    c.frame(2, 5, 39, 19, 1)
    c.rect(4, 7, 37, 8, 2)                  # highlight
    c.rect(28, 11, 33, 16, 2)               # little icon tile on the front
    c.frame(28, 11, 33, 16, 1)
    return c


def page_picture():
    c = Canvas(30, 26)
    c.rect(4, 3, 27, 25, 1)                 # shadow
    c.rect(2, 1, 25, 23, 2)                 # page
    c.frame(2, 1, 25, 23, 1)
    for y in (5, 8, 11, 14, 17):
        c.rect(5, y, 22 if y != 17 else 15, y, 1)
    c.rect(5, 5, 12, 5, 3)                  # blue title
    return c


def bstr(s):
    b = s.encode("latin-1") + b"\0"
    return struct.pack(">L", len(b)) + b


def icon(pic, objtype, deftool=None, drawer=False, stack=0):
    gadget = struct.pack(">LhhhhHHHLLLlLHL",
                         0, 0, 0, pic.w, pic.h + 1,
                         0x0004,            # GADGIMAGE, highlight by complement
                         0x0003, 0x0001,    # RELVERIFY|GADGIMMEDIATE, BOOLGADGET
                         1, 0, 0, 0, 0, 0,
                         1)                 # UserData = WB_DISKREVISION
    dob = (struct.pack(">HH", 0xE310, 1) + gadget
           + struct.pack(">BB", objtype, 0)
           + struct.pack(">LL", 1 if deftool else 0, 0)
           + struct.pack(">LL", NO_POS, NO_POS)
           + struct.pack(">LL", 1 if drawer else 0, 0)
           + struct.pack(">l", stack))
    out = dob
    if drawer:                              # OLDDRAWERDATAFILESIZE = 56
        nw = struct.pack(">hhhhBBLLLLLLLhhHHH",
                         60, 40, 420, 160, 255, 255, 0, 0, 0, 0, 0, 0, 0,
                         90, 40, 0xFFFF, 0xFFFF, 1)    # Type = WBENCHSCREEN
        out += nw + struct.pack(">ll", 0, 0)
    out += struct.pack(">hhhhhLBBL", 0, 0, pic.w, pic.h, 2, 1, 3, 0, 0) + pic.planes()
    if deftool:
        out += bstr(deftool)
    if drawer:                              # dd_Flags, dd_ViewModes (revision 1)
        out += struct.pack(">LH", 0, 0)
    return out


def readme_text():
    s = open(os.path.join(ROOT, "README.md"), encoding="utf-8").read()
    s = re.sub(r"^!\[[^\]]*\]\([^)]*\)\n\n?", "", s, flags=re.M)   # screenshots
    s = s.replace("—", "-").replace("–", "-").replace("’", "'")
    return s.encode("latin-1", "replace")


def main():
    need = ["out/IconFix", "out/IconFix.info", "IconFix.readme", "LICENSE"]
    missing = [n for n in need if not os.path.isfile(os.path.join(ROOT, n))]
    if missing:
        sys.exit("missing (run build.sh first?): " + ", ".join(missing))
    if os.path.isdir(REL):
        shutil.rmtree(REL)
    d = os.path.join(REL, "IconFix")
    os.makedirs(d)
    shutil.copyfile(os.path.join(ROOT, "IconFix.readme"), os.path.join(REL, "IconFix.readme"))
    shutil.copyfile(os.path.join(ROOT, "out/IconFix"), os.path.join(d, "IconFix"))
    shutil.copyfile(os.path.join(ROOT, "out/IconFix.info"), os.path.join(d, "IconFix.info"))
    shutil.copyfile(os.path.join(ROOT, "LICENSE"), os.path.join(d, "LICENSE"))
    open(os.path.join(d, "ReadMe"), "wb").write(readme_text())
    open(os.path.join(d, "ReadMe.info"), "wb").write(
        icon(page_picture(), 4, deftool="SYS:Utilities/MultiView"))
    open(os.path.join(REL, "IconFix.info"), "wb").write(icon(drawer_picture(), 2, drawer=True))
    for dirpath, _, names in os.walk(REL):
        for n in sorted(names):
            p = os.path.join(dirpath, n)
            print("%7d  %s" % (os.path.getsize(p), os.path.relpath(p, REL)))


if __name__ == "__main__":
    main()
