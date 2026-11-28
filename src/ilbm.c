/* ilbm.c - minimal ILBM brush reader/writer for the IconFix editor */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include "ilbm.h"

#define MAXFILE (2L * 1024 * 1024)

static ULONG get32(const UBYTE *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static UWORD get16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static void put32(UBYTE *p, ULONG v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void put16(UBYTE *p, UWORD v) { p[0] = v >> 8; p[1] = v; }

/* Unpack one ByteRun1 row of n bytes; returns the new source position or NULL. */
static const UBYTE *unpack_row(const UBYTE *src, const UBYTE *end, UBYTE *dst, LONG n)
{
    while (n > 0) {
        BYTE c;
        if (src >= end)
            return NULL;
        c = (BYTE)*src++;
        if (c >= 0) {
            LONG k = c + 1;
            if (k > n || src + k > end)
                return NULL;
            memcpy(dst, src, k);
            src += k; dst += k; n -= k;
        } else if (c != -128) {
            LONG k = -c + 1;
            if (k > n || src >= end)
                return NULL;
            memset(dst, *src++, k);
            dst += k; n -= k;
        }
    }
    return src;
}

const char *ilbm_load(const char *name, LONG maxw, LONG maxh, UBYTE **chunky,
                      LONG *wp, LONG *hp, UBYTE *pal, LONG *ncolp, LONG *transcol)
{
    BPTR fh;
    LONG size, w = 0, h = 0, planes = 0, masking = 0, comp = 0, tcol = 0;
    LONG cmapn = 0, rowbytes, nplanes, x, y, p;
    ULONG camg = 0;
    UBYTE *buf = NULL, *out = NULL, *rows = NULL;
    const UBYTE *body = NULL, *bodyend = NULL, *q, *end;
    const char *err = NULL;

    *chunky = NULL;
    if (!(fh = Open((STRPTR)name, MODE_OLDFILE)))
        return "Cannot open the file";
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size < 12 || size > MAXFILE)
        err = size < 12 ? "Not an IFF file" : "File too big";
    else if (!(buf = AllocVec(size, MEMF_ANY)))
        err = "Out of memory";
    else if (Read(fh, buf, size) != size)
        err = "Read error";
    Close(fh);
    if (err)
        goto out;
    if (memcmp(buf, "FORM", 4) || memcmp(buf + 8, "ILBM", 4)) {
        err = "Not an ILBM picture or brush";
        goto out;
    }
    end = buf + size;
    for (q = buf + 12; q + 8 <= end;) {
        ULONG len = get32(q + 4);
        const UBYTE *d = q + 8;
        if (d + len > end)
            len = end - d;
        if (!memcmp(q, "BMHD", 4) && len >= 20) {
            w = get16(d); h = get16(d + 2);
            planes = d[8]; masking = d[9]; comp = d[10];
            tcol = get16(d + 12);
        } else if (!memcmp(q, "CMAP", 4)) {
            cmapn = len / 3;
            if (cmapn > 256) cmapn = 256;
            memcpy(pal, d, cmapn * 3);
        } else if (!memcmp(q, "CAMG", 4) && len >= 4) {
            camg = get32(d);
        } else if (!memcmp(q, "BODY", 4)) {
            body = d;
            bodyend = d + len;
        }
        q = d + len + (len & 1);
    }
    if (!w || !h || !planes || !body) {
        err = "Picture has no BMHD or BODY";
        goto out;
    }
    if (camg & 0x800) {
        err = "HAM pictures cannot be used";
        goto out;
    }
    if (planes > 8) {
        err = "More than 8 bitplanes";
        goto out;
    }
    if (w > maxw || h > maxh) {
        err = "Brush is too big for an icon";
        goto out;
    }
    if (comp > 1) {
        err = "Unknown compression";
        goto out;
    }

    rowbytes = ((w + 15) >> 4) << 1;
    nplanes = planes + (masking == 1 ? 1 : 0);
    out = AllocVec(w * h, MEMF_CLEAR);
    rows = AllocVec(rowbytes * nplanes, MEMF_CLEAR);
    if (!out || !rows) {
        err = "Out of memory";
        goto out;
    }
    q = body;
    for (y = 0; y < h; y++) {
        for (p = 0; p < nplanes; p++) {
            UBYTE *r = rows + p * rowbytes;
            if (comp) {
                if (!(q = unpack_row(q, bodyend, r, rowbytes))) {
                    err = "Picture data is damaged";
                    goto out;
                }
            } else {
                if (q + rowbytes > bodyend) {
                    err = "Picture data is too short";
                    goto out;
                }
                memcpy(r, q, rowbytes);
                q += rowbytes;
            }
        }
        for (x = 0; x < w; x++) {
            UBYTE c = 0, bit = 0x80 >> (x & 7);
            for (p = 0; p < planes; p++)
                if (rows[p * rowbytes + (x >> 3)] & bit)
                    c |= 1 << p;
            out[y * w + x] = c;
        }
    }

    /* palette: EHB doubles it; a missing CMAP gets a grey ramp */
    if (camg & 0x80 && planes == 6 && cmapn >= 32) {
        for (p = 0; p < 32; p++) {
            pal[(32 + p) * 3] = pal[p * 3] >> 1;
            pal[(32 + p) * 3 + 1] = pal[p * 3 + 1] >> 1;
            pal[(32 + p) * 3 + 2] = pal[p * 3 + 2] >> 1;
        }
        cmapn = 64;
    }
    if (cmapn < (1L << planes)) {
        LONG n = 1L << planes;
        for (p = cmapn; p < n; p++)
            pal[p * 3] = pal[p * 3 + 1] = pal[p * 3 + 2] = (UBYTE)(n > 1 ? p * 255 / (n - 1) : 0);
        cmapn = n;
    }
    *chunky = out;
    out = NULL;
    *wp = w;
    *hp = h;
    *ncolp = cmapn;
    *transcol = masking == 2 ? tcol : -1;
out:
    if (out) FreeVec(out);
    if (rows) FreeVec(rows);
    if (buf) FreeVec(buf);
    return err;
}

const char *ilbm_save(const char *name, const UBYTE *chunky, LONG w, LONG h,
                      const UBYTE *pal, LONG ncol, BOOL transparent)
{
    LONG planes = 1, rowbytes = ((w + 15) >> 4) << 1, cmaplen, bodylen, total, x, y, p;
    UBYTE *buf, *d;
    BPTR fh;
    BOOL ok;

    while ((1L << planes) < ncol && planes < 8)
        planes++;
    cmaplen = (1L << planes) * 3;
    bodylen = rowbytes * planes * h;
    total = 12 + (8 + 20) + (8 + cmaplen + (cmaplen & 1)) + (8 + 4) + (8 + bodylen);
    if (!(buf = AllocVec(total, MEMF_CLEAR)))
        return "Out of memory";
    d = buf;
    memcpy(d, "FORM", 4); put32(d + 4, total - 8); memcpy(d + 8, "ILBM", 4); d += 12;

    memcpy(d, "BMHD", 4); put32(d + 4, 20); d += 8;
    put16(d, w); put16(d + 2, h);               /* x, y = 0 */
    d[8] = planes;
    d[9] = transparent ? 2 : 0;                 /* mskHasTransparentColor */
    d[10] = 0;                                  /* no compression */
    put16(d + 12, 0);                           /* transparent colour 0 */
    d[14] = 10; d[15] = 11;                     /* aspect */
    put16(d + 16, w < 320 ? 320 : w);
    put16(d + 18, h < 200 ? 200 : h);
    d += 20;

    memcpy(d, "CMAP", 4); put32(d + 4, cmaplen); d += 8;
    memcpy(d, pal, (ncol < (1L << planes) ? ncol : (1L << planes)) * 3);
    d += cmaplen + (cmaplen & 1);

    memcpy(d, "CAMG", 4); put32(d + 4, 4); put32(d + 8, 0x8000); d += 12;   /* hires */

    memcpy(d, "BODY", 4); put32(d + 4, bodylen); d += 8;
    for (y = 0; y < h; y++)
        for (p = 0; p < planes; p++) {
            for (x = 0; x < w; x++)
                if (chunky[y * w + x] & (1 << p))
                    d[x >> 3] |= 0x80 >> (x & 7);
            d += rowbytes;
        }

    if (!(fh = Open((STRPTR)name, MODE_NEWFILE))) {
        FreeVec(buf);
        return "Cannot create the file";
    }
    ok = Write(fh, buf, total) == total;
    Close(fh);
    FreeVec(buf);
    return ok ? NULL : "Write error";
}
