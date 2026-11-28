#!/usr/bin/env python3
"""Dump the structure of Amiga .info files (host-side check for IconFix).

Reports: magic, type, planar image size/depth/pens used, NewIcons tooltypes,
and any OS 3.5 IFF FORM ICON chunks (FACE/IMAG with palette).
Usage: infodump.py file.info [...]   or   infodump.py -r DIR
"""
import os, struct, sys

TYPES = {1: "DISK", 2: "DRAWER", 3: "TOOL", 4: "PROJECT", 5: "GARBAGE",
         6: "DEVICE", 7: "KICK", 8: "APPICON"}


def read_image(b, o):
    le, te, w, h, depth, imgdata, pick, onoff, nxt = struct.unpack_from(">hhhhhLBBL", b, o)
    o += 20
    rowbytes = ((w + 15) // 16) * 2
    plane = rowbytes * h
    pens = set()
    nplanes = sum(1 for i in range(depth) if pick & (1 << i))
    data = b[o:o + plane * nplanes]
    if imgdata:
        for y in range(h):
            for x in range(w):
                c = 0
                p = 0
                for i in range(depth):
                    if pick & (1 << i):
                        byte = data[p * plane + y * rowbytes + (x >> 3)]
                        if byte & (0x80 >> (x & 7)):
                            c |= 1 << i
                        p += 1
                pens.add(c)
        o += plane * nplanes
    return (w, h, depth, pens), o


def read_strlen(b, o):
    n, = struct.unpack_from(">L", b, o)
    return b[o + 4:o + 4 + n], o + 4 + n


def dump(path):
    b = open(path, "rb").read()
    out = [path]
    magic, ver = struct.unpack_from(">HH", b, 0)
    if magic != 0xE310:
        print(path, ": not an icon"); return
    # Gadget at 4: next(4) le te w h(8) flags act gtype(6) render select(8) text(4) mex(4) special(4) id(2) userdata(4)
    gflags, = struct.unpack_from(">H", b, 4 + 12)
    render, select = struct.unpack_from(">LL", b, 4 + 18)
    userdata, = struct.unpack_from(">L", b, 4 + 40)
    typ = b[48]
    deftool, tooltypes, cx, cy, drawer, toolwin, stack = struct.unpack_from(">LLllLLl", b, 50)
    o = 78
    if drawer:
        o += 56
    img1, o = read_image(b, o)
    img2 = None
    if select:
        img2, o = read_image(b, o)
    out.append(" type=%s rev=%d" % (TYPES.get(typ, typ), userdata & 0xFF))
    out.append(" img1 %dx%d d%d pens=%s" % (img1[0], img1[1], img1[2], sorted(img1[3])))
    if img2:
        out.append(" img2 d%d pens=%s" % (img2[2], sorted(img2[3])))
    newicon = False
    if deftool:
        s, o = read_strlen(b, o)
    if tooltypes:
        n, = struct.unpack_from(">L", b, o); o += 4
        for _ in range(n // 4 - 1):
            s, o = read_strlen(b, o)
            if s.startswith(b"IM1=") or s.startswith(b"*** DON'T EDIT"):
                newicon = True
    if toolwin:
        s, o = read_strlen(b, o)
    if drawer and (userdata & 0xFF) == 1:
        o += 6
    if newicon:
        out.append(" NEWICONS")
    rest = b[o:]
    i = rest.find(b"FORM")
    if i >= 0 and rest[i + 8:i + 12] == b"ICON":
        chunks = []
        p = i + 12
        end = i + 8 + struct.unpack_from(">L", rest, i + 4)[0]
        while p + 8 <= end:
            cid = rest[p:p + 4].decode("latin1")
            ln, = struct.unpack_from(">L", rest, p + 4)
            info = cid
            if cid == "IMAG":
                tr, nc, flags, ic, pc, depth = struct.unpack_from(">BBBBBB", rest, p + 8)
                info += "(colors=%d%s)" % (nc + 1, ",pal" if flags & 2 else "")
            chunks.append(info)
            p += 8 + ln + (ln & 1)
        out.append(" COLORICON " + " ".join(chunks))
    print("".join(out))


def main():
    args = sys.argv[1:]
    if args and args[0] == "-r":
        for root, _, files in os.walk(args[1]):
            for f in sorted(files):
                if f.lower().endswith(".info"):
                    try:
                        dump(os.path.join(root, f))
                    except Exception as e:
                        print(os.path.join(root, f), ": error", e)
    else:
        for a in args:
            dump(a)


if __name__ == "__main__":
    main()
