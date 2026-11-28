/* conv.h - icon classification and planar -> colour conversion (shared by CLI and GUI) */
#ifndef ICONFIX_CONV_H
#define ICONFIX_CONV_H

#include <exec/types.h>
#include <workbench/workbench.h>
#include <intuition/intuition.h>

enum IconFormat {
    FMT_NONE,        /* no usable image */
    FMT_PLANAR4,     /* planar, pens 0-3 only: fine on any Workbench */
    FMT_PLANAR8,     /* planar using pens >= 4 and no palette: needs fixing */
    FMT_COLOUR,      /* OS 3.5 palette-mapped (GlowIcon / 3.2 set / IconFix) */
    FMT_NEWICON      /* NewIcons (icon.library loads it palette-mapped) */
};

struct IconClass {
    enum IconFormat format;
    WORD width, height;      /* of the image that counts (colour if any, else planar) */
    WORD pwidth, pheight;    /* planar image */
    WORD pdepth;
    LONG maxpen;             /* highest planar pen used (normal + selected) */
    LONG colours;            /* palette size of a colour icon */
    BOOL selimage;           /* has a real second image */
    BOOL fixable;            /* Fix would change it (planar with the current palette,
                                or NewIcons when conv_newicons is set) */
    BOOL undoable;           /* colour image could be dropped, planar is a full image */
};

/* Largest colour icon: the FORM ICON FACE chunk stores width-1 and height-1 in a byte. */
#define CONV_MAXDIM 256

extern UBYTE conv_palette[256 * 3];
extern LONG conv_palsize;
extern BOOL conv_newicons;               /* convert NewIcons to colour icons too */
extern const UBYTE conv_wb4[4 * 3];       /* 3.x Workbench pens 0-3 */
extern const UBYTE conv_magicwb[8 * 3];   /* MagicWB pens 0-7 */

/* Planar Image -> one byte per pixel (out may be NULL). Highest pen, -1 if bad. */
LONG conv_planar_chunky(struct Image *im, UBYTE *out);
/* The select image if it is a real image the same size as the normal one. */
struct Image *conv_select_image(struct DiskObject *dob);

/* Fill *ic for a DiskObject loaded with ICONGETA_RemapIcon FALSE. */
void conv_classify(struct DiskObject *dob, struct IconClass *ic);

/* Add a colour image built from the planar image(s). The two chunky buffers
   are returned in *buf1 and *buf2 and must be freed with conv_freebufs() only
   after FreeDiskObject(). Returns 0 on success or a short reason string. */
const char *conv_apply(struct DiskObject *dob, BOOL force, BOOL opaque,
                       UBYTE **buf1, UBYTE **buf2, LONG *ncol);
void conv_freebufs(UBYTE **buf1, UBYTE **buf2);

/* Load the CMAP of an ILBM picture as the palette. */
BOOL conv_load_palette(const char *name);

const char *conv_typename(UBYTE type);

#endif
