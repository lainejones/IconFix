#!/usr/bin/env python3
"""List the default tool and tool types of a .info file. Usage: tooltypes.py f.info"""
import struct, sys
b = open(sys.argv[1], "rb").read()
select, = struct.unpack_from(">L", b, 4 + 22)
deftool, tts, cx, cy, drawer, toolwin, stack = struct.unpack_from(">LLllLLl", b, 50)
o = 78 + (56 if drawer else 0)
def skipimg(o):
    w, h, d, data, pick = struct.unpack_from(">hhhLB", b, o + 4)
    n = bin(pick & ((1 << d) - 1)).count("1")
    return o + 20 + (((w + 15) // 16) * 2 * h * n if data else 0)
o = skipimg(o)
if select: o = skipimg(o)
def s(o):
    n, = struct.unpack_from(">L", b, o); return b[o+4:o+4+n].rstrip(b"\0").decode("latin1"), o + 4 + n
print("stack", stack)
if deftool:
    t, o = s(o); print("default tool:", repr(t))
if tts:
    n, = struct.unpack_from(">L", b, o); o += 4
    for _ in range(n // 4 - 1):
        t, o = s(o); print("tooltype:", repr(t))
