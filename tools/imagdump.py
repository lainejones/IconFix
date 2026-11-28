#!/usr/bin/env python3
"""Decode the OS 3.5 colour image (FORM ICON / IMAG) of a .info file and print the
first rows of image 1 as palette indices (. = 0 when transparent handling is off).
Usage: imagdump.py file.info
"""
import struct, sys
def bits(data, depth, n):
    out=[]; acc=0; nb=0; i=0
    while len(out)<n and i<=len(data):
        while nb<depth and i<len(data):
            acc=(acc<<8)|data[i]; i+=1; nb+=8
        if nb<depth: break
        nb-=depth; out.append((acc>>nb)&((1<<depth)-1))
    return out
def unpack(data, depth, n):
    # RLE on a bit stream of depth-bit values: control value is 8 bits
    vals=[]; acc=0; nb=0; i=0
    def get(k):
        nonlocal acc,nb,i
        while nb<k:
            acc=(acc<<8)|(data[i] if i<len(data) else 0); i+=1; nb+=8
        nb-=k; return (acc>>nb)&((1<<k)-1)
    while len(vals)<n:
        c=get(8)
        if c<128:
            for _ in range(c+1): vals.append(get(depth))
        elif c>128:
            v=get(depth)
            vals+= [v]*(257-c)
    return vals[:n]
b=open(sys.argv[1],'rb').read()
i=b.find(b'FORM')
while i>=0 and b[i+8:i+12]!=b'ICON':     # skip stray 'FORM' bytes in image data
    i=b.find(b'FORM',i+1)
p=i+12; end=i+8+struct.unpack_from(">L",b,i+4)[0]
w=h=0; imgs=[]
while p<end:
    cid=b[p:p+4]; ln=struct.unpack_from(">L",b,p+4)[0]; d=b[p+8:p+8+ln]
    if cid==b'FACE': w,h=d[0]+1,d[1]+1
    if cid==b'IMAG':
        tr,nc,fl,imf,pf,dep,isz,psz=struct.unpack_from(">BBBBBBHH",d,0)
        raw=d[10:10+isz+1]
        px=unpack(raw,dep,w*h) if imf==1 else bits(raw,dep,w*h)
        imgs.append(px)
        print("IMAG w%d h%d depth%d trans=%d flags=%d colours=%d" % (w,h,dep,tr,fl,nc+1))
    p+=8+ln+(ln&1)
px=imgs[0]
for y in range(0,12):
    print("".join(".0123456789abcdef"[px[y*w+x]+1] if px[y*w+x]<16 else "#" for x in range(w)))
