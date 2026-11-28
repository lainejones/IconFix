/* conv.c - icon classification and planar -> colour conversion */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <workbench/icon.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <string.h>
#include "conv.h"

/* MagicWB palette, pens 0-7 */
UBYTE conv_palette[256 * 3] = {
    0x95, 0x95, 0x95,  0x00, 0x00, 0x00,  0xFF, 0xFF, 0xFF,  0x3B, 0x67, 0xA2,
    0x7B, 0x7B, 0x7B,  0xAF, 0xAF, 0xAF,  0xAA, 0x90, 0x7C,  0xFF, 0xA9, 0x97
};
LONG conv_palsize = 8;
BOOL conv_newicons = FALSE;

/* Standard 3.x Workbench colours for 4-colour icons */
const UBYTE conv_wb4[4 * 3] = {
    0xAA, 0xAA, 0xAA,  0x00, 0x00, 0x00,  0xFF, 0xFF, 0xFF,  0x66, 0x88, 0xBB
};
const UBYTE conv_magicwb[8 * 3] = {
    0x95, 0x95, 0x95,  0x00, 0x00, 0x00,  0xFF, 0xFF, 0xFF,  0x3B, 0x67, 0xA2,
    0x7B, 0x7B, 0x7B,  0xAF, 0xAF, 0xAF,  0xAA, 0x90, 0x7C,  0xFF, 0xA9, 0x97
};

/* Planar Image -> one byte per pixel (out may be NULL to only find the
   highest pen).  Returns highest pen used, -1 on a bad image. */
LONG conv_planar_chunky(struct Image *im, UBYTE *out)
{
    LONG rowbytes = ((im->Width + 15) >> 4) << 1;
    LONG planesize = rowbytes * im->Height;
    LONG x, y, p, k, maxpen = 0;
    UBYTE *planes[8];

    if (im->Depth < 1 || im->Depth > 8 || !im->ImageData)
        return -1;
    for (p = 0, k = 0; p < im->Depth; p++)
        planes[p] = (im->PlanePick & (1 << p)) ? (UBYTE *)im->ImageData + planesize * k++ : NULL;

    for (y = 0; y < im->Height; y++) {
        for (x = 0; x < im->Width; x++) {
            LONG off = y * rowbytes + (x >> 3);
            UBYTE bit = 0x80 >> (x & 7), c = 0;
            for (p = 0; p < im->Depth; p++) {
                if (planes[p]) {
                    if (planes[p][off] & bit)
                        c |= 1 << p;
                } else if (im->PlaneOnOff & (1 << p))
                    c |= 1 << p;
            }
            if (out)
                *out++ = c;
            if (c > maxpen)
                maxpen = c;
        }
    }
    return maxpen;
}

/* The select image if it is a real, same-sized image, else NULL. */
struct Image *conv_select_image(struct DiskObject *dob)
{
    struct Gadget *g = &dob->do_Gadget;
    struct Image *im1 = (struct Image *)g->GadgetRender, *im2;

    if (!(g->Flags & GFLG_GADGIMAGE) || (g->Flags & GFLG_GADGHIGHBITS) != GFLG_GADGHIMAGE)
        return NULL;
    im2 = (struct Image *)g->SelectRender;
    if (!im1 || !im2 || !im2->ImageData || im2->Width != im1->Width || im2->Height != im1->Height)
        return NULL;
    return im2;
}

void conv_classify(struct DiskObject *dob, struct IconClass *ic)
{
    struct Image *im1 = (struct Image *)dob->do_Gadget.GadgetRender, *im2;
    LONG pm = FALSE, ni = FALSE, w = 0, h = 0, n = 0, real2 = FALSE;

    memset(ic, 0, sizeof(*ic));
    IconControl(dob, ICONCTRLA_IsPaletteMapped, (ULONG)&pm, TAG_END);
    IconControl(dob, ICONCTRLA_IsNewIcon, (ULONG)&ni, TAG_END);

    if (im1 && im1->ImageData) {
        ic->pwidth = im1->Width;
        ic->pheight = im1->Height;
        ic->pdepth = im1->Depth;
        ic->maxpen = conv_planar_chunky(im1, NULL);
        if ((im2 = conv_select_image(dob))) {
            LONG m2 = conv_planar_chunky(im2, NULL);
            if (m2 > ic->maxpen)
                ic->maxpen = m2;
        }
    } else
        ic->maxpen = -1;

    if (pm) {
        IconControl(dob, ICONCTRLA_GetWidth, (ULONG)&w, ICONCTRLA_GetHeight, (ULONG)&h,
                    ICONCTRLA_GetPaletteSize1, (ULONG)&n, ICONCTRLA_HasRealImage2, (ULONG)&real2,
                    TAG_END);
        ic->format = ni ? FMT_NEWICON : FMT_COLOUR;
        ic->width = w;
        ic->height = h;
        ic->colours = n;
        ic->selimage = real2 != 0;
        ic->undoable = !ni && ic->pwidth == w && ic->pheight == h && ic->pdepth >= 2;
        ic->fixable = ni && conv_newicons;   /* rewritten as an OS 3.5 colour icon */
        return;
    }
    ic->width = ic->pwidth;
    ic->height = ic->pheight;
    ic->selimage = conv_select_image(dob) != NULL;
    if (ic->maxpen < 0)
        ic->format = FMT_NONE;
    else if (ic->maxpen < 4)
        ic->format = FMT_PLANAR4;
    else
        ic->format = FMT_PLANAR8;
    ic->colours = ic->maxpen + 1;
    ic->fixable = ic->format == FMT_PLANAR8 && ic->maxpen < conv_palsize &&
                  ic->pwidth <= CONV_MAXDIM && ic->pheight <= CONV_MAXDIM;
}

const char *conv_apply(struct DiskObject *dob, BOOL force, BOOL opaque,
                       UBYTE **buf1, UBYTE **buf2, LONG *ncolp)
{
    struct Image *im1 = (struct Image *)dob->do_Gadget.GadgetRender;
    struct Image *im2 = conv_select_image(dob);
    UBYTE *c1, *c2 = NULL;
    LONG pm = FALSE, ni = FALSE, max1, max2 = 0, ncol, size;
    ULONG trans = opaque ? (ULONG)-1 : 0UL;

    *buf1 = *buf2 = NULL;
    IconControl(dob, ICONCTRLA_IsPaletteMapped, (ULONG)&pm, TAG_END);
    IconControl(dob, ICONCTRLA_IsNewIcon, (ULONG)&ni, TAG_END);
    if (ni)                 /* already loaded palette-mapped: only needs writing */
        return conv_newicons ? NULL : "NewIcons";
    if (pm)
        return "already a colour icon";
    if (!im1 || !im1->ImageData || im1->Width < 1 || im1->Height < 1)
        return "no image";
    if (im1->Width > CONV_MAXDIM || im1->Height > CONV_MAXDIM)
        return "bigger than 256x256, the colour icon limit";

    size =(LONG)im1->Width * im1->Height;
    if (!(c1 = AllocVec(size, MEMF_ANY)))
        return "out of memory";
    *buf1 = c1;
    if (im2) {
        if (!(c2 = AllocVec(size, MEMF_ANY)))
            return "out of memory";
        *buf2 = c2;
    }
    max1 = conv_planar_chunky(im1, c1);
    if (im2)
        max2 = conv_planar_chunky(im2, c2);
    if (max1 < 0 || max2 < 0)
        return "bad image depth";
    if (max2 > max1)
        max1 = max2;
    if (max1 < 4 && !force)
        return "4-colour icon, fine as it is";
    if (max1 >= conv_palsize)
        return "uses more pens than the palette has";
    ncol = max1 + 1;
    if (ncolp)
        *ncolp = ncol;

    IconControl(dob,
                ICONCTRLA_SetWidth, (ULONG)im1->Width,
                ICONCTRLA_SetHeight, (ULONG)im1->Height,
                ICONCTRLA_SetPaletteSize1, (ULONG)ncol,
                ICONCTRLA_SetPalette1, (ULONG)conv_palette,
                ICONCTRLA_SetImageData1, (ULONG)c1,
                ICONCTRLA_SetTransparentColor1, trans,
                TAG_END);
    if (c2)
        IconControl(dob,
                    ICONCTRLA_SetPaletteSize2, (ULONG)ncol,
                    ICONCTRLA_SetPalette2, (ULONG)conv_palette,
                    ICONCTRLA_SetImageData2, (ULONG)c2,
                    ICONCTRLA_SetTransparentColor2, trans,
                    TAG_END);
    return NULL;
}

void conv_freebufs(UBYTE **buf1, UBYTE **buf2)
{
    if (*buf1) FreeVec(*buf1);
    if (*buf2) FreeVec(*buf2);
    *buf1 = *buf2 = NULL;
}

BOOL conv_load_palette(const char *name)
{
    BPTR fh = Open((STRPTR)name, MODE_OLDFILE);
    UBYTE hdr[12], ch[8];
    BOOL ok = FALSE;

    if (!fh)
        return FALSE;
    if (Read(fh, hdr, 12) == 12 && !memcmp(hdr, "FORM", 4) && !memcmp(hdr + 8, "ILBM", 4)) {
        while (Read(fh, ch, 8) == 8) {
            ULONG len = ((ULONG)ch[4] << 24) | ((ULONG)ch[5] << 16) | ((ULONG)ch[6] << 8) | ch[7];
            if (!memcmp(ch, "CMAP", 4)) {
                ULONG n = len / 3;
                if (n > 256) n = 256;
                if (n >= 2 && Read(fh, conv_palette, n * 3) == (LONG)(n * 3)) {
                    conv_palsize = n;
                    ok = TRUE;
                }
                break;
            }
            if (Seek(fh, (len + 1) & ~1, OFFSET_CURRENT) < 0)
                break;
        }
    }
    Close(fh);
    if (!ok)
        SetIoErr(ERROR_OBJECT_WRONG_TYPE);
    return ok;
}

const char *conv_typename(UBYTE type)
{
    static const char *names[] = { "?", "Disk", "Drawer", "Tool", "Project",
                                   "Trashcan", "Device", "Kick", "AppIcon" };
    return type < 9 ? names[type] : "?";
}
