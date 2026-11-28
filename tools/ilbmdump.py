#!/usr/bin/env python3
"""Print BMHD/CMAP of an ILBM and its pixels as palette indices (pixels only for
uncompressed BODY, as IconFix writes). Usage: ilbmdump.py f.iff"""
import struct, sys
b = open(sys.argv[1], "rb").read()
assert b[:4] == b"FORM" and b[8:12] == b"ILBM", "not ILBM"
p = 12; ch = {}
while p + 8 <= len(b):
    cid = b[p:p+4]; ln = struct.unpack_from(">L", b, p+4)[0]; ch[cid] = b[p+8:p+8+ln]; p += 8 + ln + (ln & 1)
w, h, x, y, pl, msk, comp, pad, tc = struct.unpack_from(">HHhhBBBBH", ch[b"BMHD"])
print("%dx%d planes=%d masking=%d comp=%d transcol=%d" % (w, h, pl, msk, comp, tc))
cm = ch.get(b"CMAP", b""); print("CMAP", [cm[i:i+3].hex() for i in range(0, len(cm), 3)])
rb = ((w + 15) // 16) * 2; body = ch[b"BODY"]; q = 0
for yy in range(h):
    rows = []
    for pp in range(pl):
        rows.append(body[q:q+rb]); q += rb
    print("".join("%x" % sum(((rows[pp][xx >> 3] >> (7 - (xx & 7))) & 1) << pp for pp in range(pl)) for xx in range(w)))
