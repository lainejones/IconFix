#ifndef ICONFIX_ILBM_H
#define ICONFIX_ILBM_H

#include <exec/types.h>

/* Read an ILBM picture/brush into one byte per pixel.  *chunky is AllocVec'd
   (free with FreeVec).  pal receives up to 256 RGB triples, *ncol their count,
   *transcol the transparent colour or -1.  Returns NULL or an error text. */
const char *ilbm_load(const char *name, LONG maxw, LONG maxh, UBYTE **chunky,
                      LONG *w, LONG *h, UBYTE *pal, LONG *ncol, LONG *transcol);

/* Write chunky data as an uncompressed ILBM brush.  If transparent, colour 0
   is the transparent colour.  Returns NULL or an error text. */
const char *ilbm_save(const char *name, const UBYTE *chunky, LONG w, LONG h,
                      const UBYTE *pal, LONG ncol, BOOL transparent);

#endif
