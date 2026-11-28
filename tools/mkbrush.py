#!/usr/bin/env python3
"""Make a test ILBM brush (ByteRun1, transparent colour 0): 48x24, 4 colours.
Grey-free so its colours must be added to an icon palette: red, yellow, green.
Usage: mkbrush.py out.iff"""
import struct, sys
W, H, P = 48, 24, 2
pal = [(0, 0, 0), (220, 30, 30), (240, 220, 40), (30, 170, 60)]
px = [[0] * W for _ in range(H)]
for y in range(H):
    for x in range(W):
        if 2 <= y < 22 and 2 <= x < 46:
            px[y][x] = 1 + ((x // 8 + y // 8) % 3)      # checker of 3 colours
rb = ((W + 15) // 16) * 2
def byterun(row):
    out = bytearray(); i = 0
    while i < len(row):
        j = i
        while j + 1 < len(row) and row[j + 1] == row[i] and j - i < 126: j += 1
        if j > i:
            out += bytes([257 - (j - i + 1) & 0xFF, row[i]]); i = j + 1
        else:
            k = i
            while k + 1 < len(row) and row[k + 1] != row[k] and k - i < 127: k += 1
            out += bytes([k - i]) + bytes(row[i:k + 1]); i = k + 1
    return out
body = bytearray()
for y in range(H):
    for p in range(P):
        row = bytearray(rb)
        for x in range(W):
            if px[y][x] & (1 << p): row[x >> 3] |= 0x80 >> (x & 7)
        body += byterun(row)
def chunk(cid, data):
    return cid + struct.pack(">L", len(data)) + data + (b"\0" if len(data) & 1 else b"")
bmhd = struct.pack(">HHhhBBBBHBBhh", W, H, 0, 0, P, 2, 1, 0, 0, 10, 11, 320, 200)
cmap = bytes(c for rgb in pal for c in rgb)
form = b"ILBM" + chunk(b"BMHD", bmhd) + chunk(b"CMAP", cmap) + chunk(b"BODY", bytes(body))
open(sys.argv[1], "wb").write(b"FORM" + struct.pack(">L", len(form)) + form)
