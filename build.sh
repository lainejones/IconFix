#!/bin/sh
# Build IconFix with amiga-gcc. Run inside WSL:
#   cd /mnt/c/projects/IconFix && ./build.sh
set -e
export PATH=/opt/amiga/bin:$PATH
CC=m68k-amigaos-gcc
CFLAGS="-Os -noixemul -Wall -Wno-pointer-sign -fomit-frame-pointer -fno-auto-inc-dec"
mkdir -p out
# Strip at link time (-s); never m68k-amigaos-strip.
$CC $CFLAGS -s -o out/IconFix src/iconfix.c src/conv.c src/gui.c src/editor.c src/ilbm.c -lamiga
# debug build: logs GUI stages to Test:dbg.txt
$CC $CFLAGS -s -DDEBUGLOG='"Test:dbg.txt"' -o out/IconFix.dbg src/iconfix.c src/conv.c src/gui.c src/editor.c src/ilbm.c -lamiga
python3 tools/mkicon.py out/IconFix.info
ls -l out
