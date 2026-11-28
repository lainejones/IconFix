#!/usr/bin/env python3
"""Write IconFix's own Workbench icon (classic 4-colour planar WBTOOL, 16 KB stack).

Picture: an icon tile (white, black frame) holding a small 2x2 colour chart,
with a blue tick in the corner.  Pens: 0 grey, 1 black, 2 white, 3 blue.
Usage: mkicon.py out/IconFix.info
"""
import struct, sys

W, H, DEPTH = 40, 22, 2
ROWBYTES = ((W + 15) // 16) * 2
px = [[0] * W for _ in range(H)]


def rect(x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if 0 <= x < W and 0 <= y < H:
                px[y][x] = c


def frame(x0, y0, x1, y1, c):
    rect(x0, y0, x1, y0, c); rect(x0, y1, x1, y1, c)
    rect(x0, y0, x0, y1, c); rect(x1, y0, x1, y1, c)


# shadow, tile, frame
rect(5, 3, 31, 21, 1)
rect(3, 1, 29, 19, 2)
frame(3, 1, 29, 19, 1)
# 2x2 chart: black / blue / blue / black squares with white gaps
rect(7, 4, 14, 9, 1)
rect(17, 4, 25, 9, 3)
rect(7, 11, 14, 16, 3)
rect(17, 11, 25, 16, 1)
# tick
for i, (x, y) in enumerate([(28, 13), (29, 14), (30, 15), (31, 16), (32, 15), (33, 14),
                            (34, 13), (35, 12), (36, 11), (37, 10), (38, 9)]):
    rect(x, y - 1, x + 1, y + 1, 3)


def planes():
    out = b""
    for p in range(DEPTH):
        for y in range(H):
            row = bytearray(ROWBYTES)
            for x in range(W):
                if px[y][x] & (1 << p):
                    row[x >> 3] |= 0x80 >> (x & 7)
            out += bytes(row)
    return out


def build():
    gadget = struct.pack(">LhhhhHHHLLLlLHL",
                         0, 0, 0, W, H + 1,
                         0x0004,          # GFLG_GADGIMAGE, highlight by complement
                         0x0003,          # RELVERIFY | GADGIMMEDIATE
                         0x0001,          # BOOLGADGET
                         1, 0, 0, 0, 0, 0,
                         1)               # UserData = WB_DISKREVISION
    dobj = (struct.pack(">HH", 0xE310, 1) + gadget
            + struct.pack(">BB", 3, 0)              # WBTOOL
            + struct.pack(">LL", 0, 0)              # no default tool, no tooltypes
            + struct.pack(">LL", 0x80000000, 0x80000000)  # NO_ICON_POSITION (unsigned)
            + struct.pack(">LL", 0, 0)              # drawer data, tool window
            + struct.pack(">l", 16384))             # stack
    image = struct.pack(">hhhhhLBBL", 0, 0, W, H, DEPTH, 1, 3, 0, 0)
    return dobj + image + planes()


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as f:
        f.write(build())
