/*
 * editor.c - IconFix icon editor (ReAction)
 *
 * Edits an icon as chunky images (normal + selected) with one shared
 * palette, and saves it as an OS 3.5+ colour icon.  With "Update old-style
 * image" and at most 8 colours, the planar image is rebuilt as well so the
 * icon keeps working on older Workbenches.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <utility/hooks.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/space.h>
#include <gadgets/checkbox.h>
#include <gadgets/slider.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <gadgets/listbrowser.h>
#include <gadgets/chooser.h>
#include <libraries/asl.h>
#include <images/label.h>
#include <images/bevel.h>
#include <reaction/reaction_macros.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/space.h>
#include <proto/checkbox.h>
#include <proto/slider.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/listbrowser.h>
#include <proto/chooser.h>
#include <proto/asl.h>
#include <proto/label.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include "conv.h"
#include "ilbm.h"
#include "editor.h"

struct Library *AslBase = NULL;

/* See gui.c: the ReAction "End" macro needs amiga.lib's NewObject(). */
#undef NewObject

extern struct Library *SliderBase, *StringBase, *IntegerBase, *ChooserBase;

#ifdef DEBUGLOG
void dbg(const char *s);
#define EDBG(...) do { char b_[100]; snprintf(b_, sizeof(b_), __VA_ARGS__); dbg(b_); } while (0)
#else
#define EDBG(...)
#endif

#define MAXW 256
#define MAXH 256

enum { E_CANVAS = 100, E_SWATCH, E_PENCIL, E_FILL, E_PICK, E_UNDO, E_WHICH,
       E_RED, E_GREEN, E_BLUE, E_ADDCOL, E_TRANS, E_PLANAR, E_DEFTOOL, E_STACK,
       E_SAVE, E_CANCEL, E_TT, E_TTSTR, E_TTNEW, E_TTDEL, E_LOADBRUSH, E_SAVEBRUSH };
enum { T_PENCIL, T_FILL, T_PICK, T_LINE, T_BOX, T_FBOX, T_CIRC, T_FCIRC };
enum { E_LINE = 140, E_BOX, E_FBOX, E_CLEAR, E_FLIPH, E_FLIPV, E_SHL, E_SHR, E_SHU, E_SHD,
       E_COPYOTHER, E_TYPE, E_CIRC, E_FCIRC };

/* Chooser order = do_Type - 1 (WBDISK .. WBAPPICON) */
static STRPTR type_labels[] = { (STRPTR)"Disk", (STRPTR)"Drawer", (STRPTR)"Tool",
    (STRPTR)"Project", (STRPTR)"Trashcan", (STRPTR)"Device", (STRPTR)"Kick",
    (STRPTR)"AppIcon", NULL };

#define MAXTT 64

static struct {
    char path[512];
    WORD w, h;
    UBYTE *img[2];
    BOOL has2;
    UBYTE pal[256 * 3];
    LONG ncol;
    LONG pens[256];
    BOOL transparent, updplanar, hastool;
    int which, tool;
    LONG cur;
    UBYTE *undo;
    int undowhich;
    BOOL canundo, dirty, painting;
    LONG paintcol, lastx, lasty;
    BOOL shaping;            /* line/box drag in progress */
    LONG ax, ay;             /* its anchor */
    LONG bx0, by0, bx1, by1; /* bounding box of the last preview, bx0 < 0: none */
    char deftool[256];
    LONG stack;
    UBYTE type;
    char *tt[MAXTT];         /* tool types (AllocVec'd strings) */
    LONG ntt, ttsel;
    /* canvas geometry from the last render */
    LONG zoom, ox, oy;
    /* swatch geometry */
    LONG sx, sy, scols, scw, sch;
} E;

static struct Screen *escr;
static struct DrawInfo *edri;
static struct ColorMap *ecm;
static Object *ewin, *g_canvas, *g_swatch, *g_pencil, *g_fill, *g_pick, *g_which,
              *g_red, *g_green, *g_blue, *g_trans, *g_planar, *g_deftool, *g_stack,
              *g_estatus, *g_group, *g_tt, *g_ttstr, *g_line, *g_box, *g_fbox, *g_type,
              *g_circ, *g_fcirc;
static struct Window *ew;
static struct List ttlist;
static char estatus[120], whichtext[40], brushpath[512];

/* ------------------------------------------------------------------ */
/* Pens */

static void release_pens(void)
{
    LONG i;
    for (i = 0; i < 256; i++) {
        if (E.pens[i] >= 0)
            ReleasePen(ecm, E.pens[i]);
        E.pens[i] = -1;
    }
}

static void obtain_pen(LONG i)
{
    ULONG r = E.pal[i * 3], g = E.pal[i * 3 + 1], b = E.pal[i * 3 + 2];
    if (E.pens[i] >= 0)
        ReleasePen(ecm, E.pens[i]);
    E.pens[i] = ObtainBestPen(ecm, r * 0x01010101, g * 0x01010101, b * 0x01010101,
                              OBP_Precision, PRECISION_IMAGE, TAG_END);
    if (E.pens[i] < 0)
        E.pens[i] = -1;
}

static LONG pen_of(LONG i)
{
    return E.pens[i] >= 0 ? E.pens[i] : edri->dri_Pens[TEXTPEN];
}

/* ------------------------------------------------------------------ */
/* Drawing */

static void set_estatus(const char *s)
{
    strncpy(estatus, s, sizeof(estatus) - 1);
    if (ew)
        SetGadgetAttrs((struct Gadget *)g_estatus, ew, NULL, GA_Text, (ULONG)estatus, TAG_END);
}

static void draw_cell(struct RastPort *rp, LONG x, LONG y)
{
    LONG z = E.zoom, gap = z >= 4 ? 1 : 0;
    LONG px = E.ox + x * z, py = E.oy + y * z;
    UBYTE c = E.img[E.which][y * E.w + x];

    if (c == 0 && E.transparent) {
        SetAPen(rp, edri->dri_Pens[BACKGROUNDPEN]);
        RectFill(rp, px, py, px + z - 1 - gap, py + z - 1 - gap);
        if (z >= 5) {
            SetAPen(rp, edri->dri_Pens[SHINEPEN]);
            RectFill(rp, px + z / 2 - 1, py + z / 2 - 1, px + z / 2, py + z / 2);
        }
    } else {
        SetAPen(rp, pen_of(c));
        RectFill(rp, px, py, px + z - 1 - gap, py + z - 1 - gap);
    }
}

static void draw_canvas(struct RastPort *rp, struct IBox *box)
{
    LONG x, y, z;

    SetAPen(rp, edri->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, box->Left, box->Top, box->Left + box->Width - 1, box->Top + box->Height - 1);
    z = (box->Width - 2) / E.w;
    if ((box->Height - 2) / E.h < z)
        z = (box->Height - 2) / E.h;
    if (z < 1) z = 1;
    if (z > 16) z = 16;
    E.zoom = z;
    E.ox = box->Left + (box->Width - E.w * z) / 2;
    E.oy = box->Top + (box->Height - E.h * z) / 2;
    if (z >= 4) {
        SetAPen(rp, edri->dri_Pens[SHADOWPEN]);
        RectFill(rp, E.ox - 1, E.oy - 1, E.ox + E.w * z - 1, E.oy + E.h * z - 1);
    }
    for (y = 0; y < E.h; y++)
        for (x = 0; x < E.w; x++)
            draw_cell(rp, x, y);
}

static void draw_swatches(struct RastPort *rp, struct IBox *box)
{
    LONG i, cw = 12, ch = 10, cols = box->Width / cw;

    SetAPen(rp, edri->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, box->Left, box->Top, box->Left + box->Width - 1, box->Top + box->Height - 1);
    if (cols < 1) cols = 1;
    E.sx = box->Left; E.sy = box->Top; E.scols = cols; E.scw = cw; E.sch = ch;
    for (i = 0; i < E.ncol; i++) {
        LONG x = box->Left + (i % cols) * cw, y = box->Top + (i / cols) * ch;
        if (y + ch > box->Top + box->Height)
            break;
        SetAPen(rp, i == E.cur ? edri->dri_Pens[TEXTPEN] : edri->dri_Pens[SHADOWPEN]);
        RectFill(rp, x, y, x + cw - 2, y + ch - 2);
        SetAPen(rp, pen_of(i));
        RectFill(rp, x + 2, y + 2, x + cw - 4, y + ch - 4);
        if (i == E.cur) {
            SetAPen(rp, edri->dri_Pens[SHINEPEN]);
            RectFill(rp, x + 1, y + 1, x + cw - 3, y + 1);
        }
    }
}

static ULONG erender_func(struct Hook *h __asm("a0"), Object *o __asm("a2"),
                          struct gpRender *msg __asm("a1"))
{
    struct IBox *box = NULL;
    GetAttr(SPACE_AreaBox, o, (ULONG *)&box);
    if (!box || !msg->gpr_RPort)
        return 0;
    if (h->h_Data)
        draw_swatches(msg->gpr_RPort, box);
    else
        draw_canvas(msg->gpr_RPort, box);
    return 0;
}

static struct Hook hook_canvas = { { NULL, NULL }, NULL, NULL, (APTR)0 };
static struct Hook hook_swatch = { { NULL, NULL }, NULL, NULL, (APTR)1 };

static void refresh(Object *g)
{
    if (ew)
        RefreshGList((struct Gadget *)g, ew, NULL, 1);
}

/* ------------------------------------------------------------------ */
/* Editing */

/* "RRGGBB" for palette entry i (libnix sprintf mangles %02X). */
static const char *hexcol(LONG i, char *out)
{
    static const char hx[] = "0123456789ABCDEF";
    int k;
    for (k = 0; k < 3; k++) {
        UBYTE v = E.pal[i * 3 + k];
        out[k * 2] = hx[v >> 4];
        out[k * 2 + 1] = hx[v & 15];
    }
    out[6] = 0;
    return out;
}

static void colour_status(void)
{
    char buf[80], hex[8];
    snprintf(buf, sizeof(buf), "Colour %ld of %ld: #%s%s", (long)E.cur, (long)E.ncol,
             hexcol(E.cur, hex), E.cur == 0 && E.transparent ? " (transparent)" : "");
    set_estatus(buf);
}

static void set_sliders(void)
{
    if (!ew)
        return;
    SetGadgetAttrs((struct Gadget *)g_red, ew, NULL, SLIDER_Level, (ULONG)E.pal[E.cur * 3], TAG_END);
    SetGadgetAttrs((struct Gadget *)g_green, ew, NULL, SLIDER_Level, (ULONG)E.pal[E.cur * 3 + 1], TAG_END);
    SetGadgetAttrs((struct Gadget *)g_blue, ew, NULL, SLIDER_Level, (ULONG)E.pal[E.cur * 3 + 2], TAG_END);
}

static void select_colour(LONG i)
{
    if (i < 0 || i >= E.ncol)
        return;
    E.cur = i;
    refresh(g_swatch);
    set_sliders();
    colour_status();
}

static void save_undo(void)
{
    CopyMem(E.img[E.which], E.undo, E.w * E.h);
    E.undowhich = E.which;
    E.canundo = TRUE;
}

static void plot(LONG x, LONG y, UBYTE c)
{
    UBYTE *p;
    if (x < 0 || y < 0 || x >= E.w || y >= E.h)
        return;
    p = &E.img[E.which][y * E.w + x];
    if (*p == c)
        return;
    *p = c;
    E.dirty = TRUE;
    draw_cell(ew->RPort, x, y);
}

static void line(LONG x0, LONG y0, LONG x1, LONG y1, UBYTE c)
{
    LONG dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    LONG dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    LONG err = dx + dy, e2;
    for (;;) {
        plot(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;                   /* taken once, before either step */
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void flood(LONG x, LONG y, UBYTE c)
{
    UBYTE *img = E.img[E.which], old = img[y * E.w + x];
    UWORD *stack;
    LONG sp = 0, max = E.w * E.h * 2;

    if (old == c || !(stack = AllocVec(max * sizeof(UWORD) * 2, MEMF_ANY)))
        return;
    stack[sp++] = x; stack[sp++] = y;
    while (sp > 0) {
        LONG py = stack[--sp], px = stack[--sp];
        if (px < 0 || py < 0 || px >= E.w || py >= E.h || img[py * E.w + px] != old)
            continue;
        img[py * E.w + px] = c;
        if (sp + 8 <= max * 2) {
            stack[sp++] = px + 1; stack[sp++] = py;
            stack[sp++] = px - 1; stack[sp++] = py;
            stack[sp++] = px;     stack[sp++] = py + 1;
            stack[sp++] = px;     stack[sp++] = py - 1;
        }
    }
    FreeVec(stack);
    E.dirty = TRUE;
    refresh(g_canvas);
}

/* Window coordinates -> pixel, FALSE if outside the image. */
static BOOL to_pixel(LONG mx, LONG my, LONG *x, LONG *y)
{
    if (!E.zoom || mx < E.ox || my < E.oy)
        return FALSE;
    *x = (mx - E.ox) / E.zoom;
    *y = (my - E.oy) / E.zoom;
    return *x < E.w && *y < E.h;
}

/* Same, but clamped to the image (for drags that leave the canvas). */
static void to_pixel_clamped(LONG mx, LONG my, LONG *x, LONG *y)
{
    LONG px = E.zoom ? (mx - E.ox) / E.zoom : 0, py = E.zoom ? (my - E.oy) / E.zoom : 0;
    if (mx < E.ox) px = 0;
    if (my < E.oy) py = 0;
    *x = px >= E.w ? E.w - 1 : px;
    *y = py >= E.h ? E.h - 1 : py;
}

/* ------------------------------------------------------------------ */
/* Shapes: drawn into the image without drawing; the caller redraws. */

static void pset(LONG x, LONG y, UBYTE c)
{
    if (x >= 0 && y >= 0 && x < E.w && y < E.h)
        E.img[E.which][y * E.w + x] = c;
}

static void line_px(LONG x0, LONG y0, LONG x1, LONG y1, UBYTE c)
{
    LONG dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    LONG dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    LONG err = dx + dy, e2;
    for (;;) {
        pset(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;                   /* taken once, before either step */
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void span(LONG xa, LONG xb, LONG y, UBYTE c)
{
    for (; xa <= xb; xa++)
        pset(xa, y, c);
}

/* Ellipse filling the box l,t - r,b (any size, even widths too).
   A. Zingl's integer rasterizer; LONG is enough for boxes up to ~600 pixels. */
static void ellipse_px(LONG x0, LONG y0, LONG x1, LONG y1, UBYTE c, BOOL fill)
{
    LONG a = x1 - x0, b = y1 - y0, b1 = b & 1;
    LONG dx = 4 * (1 - a) * b * b, dy = 4 * (b1 + 1) * a * a;
    LONG err = dx + dy + b1 * a * a, e2;

    y0 += (b + 1) / 2;
    y1 = y0 - b1;
    a = 8 * a * a;
    b1 = 8 * b * b;
    do {
        if (fill) {
            span(x0, x1, y0, c);
            span(x0, x1, y1, c);
        } else {
            pset(x1, y0, c); pset(x0, y0, c);
            pset(x0, y1, c); pset(x1, y1, c);
        }
        e2 = 2 * err;
        if (e2 <= dy) { y0++; y1--; err += dy += a; }
        if (e2 >= dx || 2 * err > dy) { x0++; x1--; err += dx += b1; }
    } while (x0 <= x1);
    while (y0 - y1 <= b) {          /* flat ends of very thin ellipses */
        pset(x0 - 1, y0, c); pset(x1 + 1, y0++, c);
        pset(x0 - 1, y1, c); pset(x1 + 1, y1--, c);
    }
}

static void shape(LONG x0, LONG y0, LONG x1, LONG y1, UBYTE c)
{
    LONG l = x0 < x1 ? x0 : x1, r = x0 < x1 ? x1 : x0;
    LONG t = y0 < y1 ? y0 : y1, b = y0 < y1 ? y1 : y0, x, y;

    switch (E.tool) {
    case T_LINE:
        line_px(x0, y0, x1, y1, c);
        break;
    case T_BOX:
        line_px(l, t, r, t, c);
        line_px(l, b, r, b, c);
        line_px(l, t, l, b, c);
        line_px(r, t, r, b, c);
        break;
    case T_FBOX:
        for (y = t; y <= b; y++)
            for (x = l; x <= r; x++)
                pset(x, y, c);
        break;
    case T_CIRC:
    case T_FCIRC:
        ellipse_px(l, t, r, b, c, E.tool == T_FCIRC);
        break;
    }
}

/* Rubber band: put back what the last preview covered (from the undo copy
   taken at the button press), draw the shape to (x,y), redraw both areas. */
static void shape_preview(LONG x, LONG y)
{
    LONG l = E.ax < x ? E.ax : x, r = E.ax < x ? x : E.ax;
    LONG t = E.ay < y ? E.ay : y, b = E.ay < y ? y : E.ay, px, py;
    LONG ul = l, ur = r, ut = t, ub = b;

    if (E.bx0 >= 0) {
        for (py = E.by0; py <= E.by1; py++)
            for (px = E.bx0; px <= E.bx1; px++)
                E.img[E.which][py * E.w + px] = E.undo[py * E.w + px];
        if (E.bx0 < ul) ul = E.bx0;
        if (E.bx1 > ur) ur = E.bx1;
        if (E.by0 < ut) ut = E.by0;
        if (E.by1 > ub) ub = E.by1;
    }
    EDBG("preview a=%ld,%ld to %ld,%ld box %ld-%ld,%ld-%ld", (long)E.ax, (long)E.ay, (long)x, (long)y,
         (long)l, (long)r, (long)t, (long)b);
    shape(E.ax, E.ay, x, y, (UBYTE)E.paintcol);
    EDBG("shape done");
    E.bx0 = l; E.bx1 = r; E.by0 = t; E.by1 = b;
    for (py = ut; py <= ub; py++)
        for (px = ul; px <= ur; px++)
            draw_cell(ew->RPort, px, py);
    E.dirty = TRUE;
}

/* ------------------------------------------------------------------ */
/* Whole-image operations on the image being edited (undoable). */

static void image_op(int op)
{
    UBYTE *img = E.img[E.which], *src;
    LONG x, y, w = E.w, h = E.h;

    save_undo();
    src = E.undo;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            LONG sx = x, sy = y;
            switch (op) {
            case E_FLIPH: sx = w - 1 - x; break;
            case E_FLIPV: sy = h - 1 - y; break;
            case E_SHL:   sx = (x + 1) % w; break;
            case E_SHR:   sx = (x + w - 1) % w; break;
            case E_SHU:   sy = (y + 1) % h; break;
            case E_SHD:   sy = (y + h - 1) % h; break;
            }
            img[y * w + x] = op == E_CLEAR ? 0 : src[sy * w + sx];
        }
    E.dirty = TRUE;
    refresh(g_canvas);
}

static void set_tool(int t)
{
    E.tool = t;
    if (!ew)
        return;
    SetGadgetAttrs((struct Gadget *)g_pencil, ew, NULL, GA_Selected, (ULONG)(t == T_PENCIL), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_fill, ew, NULL, GA_Selected, (ULONG)(t == T_FILL), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_pick, ew, NULL, GA_Selected, (ULONG)(t == T_PICK), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_line, ew, NULL, GA_Selected, (ULONG)(t == T_LINE), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_box, ew, NULL, GA_Selected, (ULONG)(t == T_BOX), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_fbox, ew, NULL, GA_Selected, (ULONG)(t == T_FBOX), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_circ, ew, NULL, GA_Selected, (ULONG)(t == T_CIRC), TAG_END);
    SetGadgetAttrs((struct Gadget *)g_fcirc, ew, NULL, GA_Selected, (ULONG)(t == T_FCIRC), TAG_END);
}

static void mouse_down(LONG mx, LONG my, BOOL right)
{
    LONG x, y;

    if (to_pixel(mx, my, &x, &y)) {
        UBYTE c = right ? 0 : (UBYTE)E.cur;
        if (E.tool == T_PICK) {
            select_colour(E.img[E.which][y * E.w + x]);
            set_tool(T_PENCIL);
            return;
        }
        EDBG("paint at %ld,%ld colour %ld (old %ld)", (long)x, (long)y, (long)c,
             (long)E.img[E.which][y * E.w + x]);
        save_undo();
        if (E.tool == T_FILL) {
            flood(x, y, c);
            return;
        }
        if (E.tool >= T_LINE) {           /* line, boxes, circles: rubber band */
            E.shaping = TRUE;
            E.paintcol = c;
            E.ax = x;
            E.ay = y;
            E.bx0 = -1;
            shape_preview(x, y);
            return;
        }
        E.painting = TRUE;
        E.paintcol = c;
        E.lastx = x;
        E.lasty = y;
        plot(x, y, c);
        return;
    }
    /* swatch? */
    if (E.scw && mx >= E.sx && my >= E.sy) {
        LONG col = (mx - E.sx) / E.scw, row = (my - E.sy) / E.sch;
        if (col < E.scols)
            select_colour(row * E.scols + col);
    }
}

static void mouse_move(LONG mx, LONG my)
{
    LONG x, y;
    char buf[80];

    if (E.shaping) {
        to_pixel_clamped(mx, my, &x, &y);
        shape_preview(x, y);
        snprintf(buf, sizeof(buf), "%ld,%ld to %ld,%ld  (%ldx%ld)", (long)E.ax, (long)E.ay,
                 (long)x, (long)y, (long)((x > E.ax ? x - E.ax : E.ax - x) + 1),
                 (long)((y > E.ay ? y - E.ay : E.ay - y) + 1));
        set_estatus(buf);
        return;
    }
    if (to_pixel(mx, my, &x, &y)) {
        if (E.painting) {
            line(E.lastx, E.lasty, x, y, (UBYTE)E.paintcol);
            E.lastx = x;
            E.lasty = y;
        } else {
            UBYTE c = E.img[E.which][y * E.w + x];
            char hex[8];
            snprintf(buf, sizeof(buf), "%ld,%ld  colour %ld #%s", (long)x, (long)y, (long)c,
                     hexcol(c, hex));
            set_estatus(buf);
        }
    }
}

static void show_which(void)
{
    sprintf(whichtext, "Editing: %s (%ldx%ld)", E.which ? "Selected" : "Normal",
            (long)E.w, (long)E.h);
    if (ew)
        SetGadgetAttrs((struct Gadget *)g_which, ew, NULL, GA_Text, (ULONG)whichtext, TAG_END);
}

/* ------------------------------------------------------------------ */
/* Load / save */

/* Index of an exact colour, adding it if there is room, else the nearest. */
static LONG find_colour(UBYTE r, UBYTE g, UBYTE b)
{
    LONG i, best = 0, bestd = 0x7fffffff;
    for (i = 0; i < E.ncol; i++) {
        LONG dr = E.pal[i * 3] - r, dg = E.pal[i * 3 + 1] - g, db = E.pal[i * 3 + 2] - b;
        LONG d = dr * dr + dg * dg + db * db;
        if (!d)
            return i;
        if (d < bestd) { bestd = d; best = i; }
    }
    if (E.ncol < 256) {
        E.pal[E.ncol * 3] = r; E.pal[E.ncol * 3 + 1] = g; E.pal[E.ncol * 3 + 2] = b;
        return E.ncol++;
    }
    return best;
}

static const char *load(const char *path)
{
    struct DiskObject *dob;
    struct IconClass ic;
    LONG size;

    strncpy(E.path, path, sizeof(E.path) - 1);
    dob = GetIconTags((STRPTR)path, ICONGETA_FailIfUnavailable, TRUE,
                      ICONGETA_RemapIcon, FALSE, TAG_END);
    if (!dob)
        return "Cannot read the icon";
    conv_classify(dob, &ic);

    if (ic.format == FMT_COLOUR || ic.format == FMT_NEWICON) {
        UBYTE *d1 = NULL, *d2 = NULL, *p1 = NULL, *p2 = NULL;
        LONG n1 = 0, n2 = 0, t1 = -1, i;
        IconControl(dob, ICONCTRLA_GetImageData1, (ULONG)&d1, ICONCTRLA_GetImageData2, (ULONG)&d2,
                    ICONCTRLA_GetPalette1, (ULONG)&p1, ICONCTRLA_GetPalette2, (ULONG)&p2,
                    ICONCTRLA_GetPaletteSize1, (ULONG)&n1, ICONCTRLA_GetPaletteSize2, (ULONG)&n2,
                    ICONCTRLA_GetTransparentColor1, (ULONG)&t1, TAG_END);
        E.w = ic.width;
        E.h = ic.height;
        if (!d1 || !p1 || n1 < 1 || E.w < 1 || E.h < 1 || E.w > MAXW || E.h > MAXH) {
            FreeDiskObject(dob);
            return "Unsupported colour icon";
        }
        size = E.w * E.h;
        E.img[0] = AllocVec(size, MEMF_CLEAR);
        E.img[1] = AllocVec(size, MEMF_CLEAR);
        E.undo = AllocVec(size, MEMF_CLEAR);
        if (!E.img[0] || !E.img[1] || !E.undo) {
            FreeDiskObject(dob);
            return "Out of memory";
        }
        CopyMem(p1, E.pal, n1 * 3);
        E.ncol = n1;
        CopyMem(d1, E.img[0], size);
        if (d2) {
            E.has2 = TRUE;
            if (p2 && n2 > 0 && (n2 != n1 || memcmp(p1, p2, n1 * 3))) {
                LONG map[256];
                for (i = 0; i < n2; i++)
                    map[i] = find_colour(p2[i * 3], p2[i * 3 + 1], p2[i * 3 + 2]);
                for (i = 0; i < size; i++)
                    E.img[1][i] = d2[i] < n2 ? map[d2[i]] : 0;
            } else
                CopyMem(d2, E.img[1], size);
        }
        /* transparent colour must be index 0 for this editor: swap it there */
        E.transparent = t1 >= 0;
        if (t1 > 0 && t1 < E.ncol) {
            UBYTE tmp[3];
            int k;
            CopyMem(&E.pal[t1 * 3], tmp, 3);
            CopyMem(&E.pal[0], &E.pal[t1 * 3], 3);
            CopyMem(tmp, &E.pal[0], 3);
            for (k = 0; k < 2; k++)
                for (i = 0; i < size; i++) {
                    if (E.img[k][i] == t1) E.img[k][i] = 0;
                    else if (E.img[k][i] == 0) E.img[k][i] = t1;
                }
        }
        E.updplanar = ic.undoable;    /* only if the planar image is a real one */
    } else {
        struct Image *im1 = (struct Image *)dob->do_Gadget.GadgetRender;
        struct Image *im2 = conv_select_image(dob);
        if (!im1 || !im1->ImageData || im1->Width < 1 || im1->Height < 1 ||
            im1->Width > MAXW || im1->Height > MAXH) {
            FreeDiskObject(dob);
            return "Icon has no usable image";
        }
        E.w = im1->Width;
        E.h = im1->Height;
        size = E.w * E.h;
        E.img[0] = AllocVec(size, MEMF_CLEAR);
        E.img[1] = AllocVec(size, MEMF_CLEAR);
        E.undo = AllocVec(size, MEMF_CLEAR);
        if (!E.img[0] || !E.img[1] || !E.undo) {
            FreeDiskObject(dob);
            return "Out of memory";
        }
        conv_planar_chunky(im1, E.img[0]);
        if (im2) {
            conv_planar_chunky(im2, E.img[1]);
            E.has2 = TRUE;
        }
        if (ic.maxpen < 4) {
            CopyMem((APTR)conv_wb4, E.pal, 12);
            E.ncol = 4;
        } else {
            LONG i, n = 1L << (im1->Depth > 8 ? 8 : im1->Depth);
            CopyMem((APTR)conv_magicwb, E.pal, 24);
            for (i = 8; i < n; i++)            /* more planes than MagicWB: greys */
                E.pal[i * 3] = E.pal[i * 3 + 1] = E.pal[i * 3 + 2] = (UBYTE)(i * 255 / (n - 1));
            E.ncol = n < 8 ? 8 : n;
        }
        E.transparent = TRUE;
        E.updplanar = TRUE;
    }

    E.type = dob->do_Type;
    E.hastool = E.type == WBTOOL || E.type == WBPROJECT;
    if (dob->do_DefaultTool)
        strncpy(E.deftool, dob->do_DefaultTool, sizeof(E.deftool) - 1);
    E.stack = dob->do_StackSize;
    if (dob->do_ToolTypes) {
        char **t;
        for (t = (char **)dob->do_ToolTypes; *t && E.ntt < MAXTT; t++) {
            /* NewIcons image lines are not tool types; they are dropped on save */
            if (!strncmp(*t, "IM1=", 4) || !strncmp(*t, "IM2=", 4) ||
                !strncmp(*t, "*** DON'T EDIT", 14))
                continue;
            if ((E.tt[E.ntt] = AllocVec(strlen(*t) + 1, MEMF_ANY)))
                strcpy(E.tt[E.ntt++], *t);
        }
    }
    FreeDiskObject(dob);
    return NULL;
}

/* Build a planar Image from chunky data (depth 1-3). */
static struct Image *make_planar(UBYTE *chunky, LONG depth)
{
    LONG rowbytes = ((E.w + 15) >> 4) << 1, plane = rowbytes * E.h;
    struct Image *im = AllocVec(sizeof(struct Image) + plane * depth, MEMF_CLEAR | MEMF_CHIP);
    LONG x, y, p;
    UBYTE *data;

    if (!im)
        return NULL;
    data = (UBYTE *)(im + 1);
    im->Width = E.w;
    im->Height = E.h;
    im->Depth = depth;
    im->ImageData = (UWORD *)data;
    im->PlanePick = (1 << depth) - 1;
    for (y = 0; y < E.h; y++)
        for (x = 0; x < E.w; x++) {
            UBYTE c = chunky[y * E.w + x];
            for (p = 0; p < depth; p++)
                if (c & (1 << p))
                    data[p * plane + y * rowbytes + (x >> 3)] |= 0x80 >> (x & 7);
        }
    return im;
}

static BOOL save(void)
{
    struct DiskObject *dob;
    struct Image *old1, *old2, *new1 = NULL, *new2 = NULL;
    STRPTR oldtool, *oldtt, newtt[MAXTT + 1];
    struct DrawerData *olddd, *newdd = NULL;
    UBYTE oldtype;
    UWORD oldflags, oldw, oldh;
    LONG maxc = 0, i, size = E.w * E.h, trans = E.transparent ? 0 : -1;
    BOOL ok;
    char msg[120];
    STRPTR s = NULL;
    ULONG n = 0;

    GetAttr(STRINGA_TextVal, g_deftool, (ULONG *)&s);
    if (s)
        strncpy(E.deftool, s, sizeof(E.deftool) - 1);
    GetAttr(INTEGER_Number, g_stack, &n);
    E.stack = n;

    dob = GetIconTags(E.path, ICONGETA_FailIfUnavailable, TRUE, ICONGETA_RemapIcon, FALSE, TAG_END);
    if (!dob) {
        set_estatus("Cannot read the icon again: not saved.");
        return FALSE;
    }
    for (i = 0; i < size; i++) {
        if (E.img[0][i] > maxc) maxc = E.img[0][i];
        if (E.has2 && E.img[1][i] > maxc) maxc = E.img[1][i];
    }
    IconControl(dob,
                ICONCTRLA_SetWidth, (ULONG)E.w,
                ICONCTRLA_SetHeight, (ULONG)E.h,
                ICONCTRLA_SetPaletteSize1, (ULONG)E.ncol,
                ICONCTRLA_SetPalette1, (ULONG)E.pal,
                ICONCTRLA_SetImageData1, (ULONG)E.img[0],
                ICONCTRLA_SetTransparentColor1, (ULONG)trans,
                TAG_END);
    if (E.has2)
        IconControl(dob,
                    ICONCTRLA_SetPaletteSize2, (ULONG)E.ncol,
                    ICONCTRLA_SetPalette2, (ULONG)E.pal,
                    ICONCTRLA_SetImageData2, (ULONG)E.img[1],
                    ICONCTRLA_SetTransparentColor2, (ULONG)trans,
                    TAG_END);

    old1 = (struct Image *)dob->do_Gadget.GadgetRender;
    old2 = (struct Image *)dob->do_Gadget.SelectRender;
    oldflags = dob->do_Gadget.Flags;
    oldw = dob->do_Gadget.Width;
    oldh = dob->do_Gadget.Height;
    oldtool = dob->do_DefaultTool;
    oldtt = dob->do_ToolTypes;
    for (i = 0; i < E.ntt; i++)
        newtt[i] = E.tt[i];
    newtt[E.ntt] = NULL;

    msg[0] = 0;
    if (E.updplanar) {
        if (maxc < 8) {
            LONG depth = maxc < 2 ? 1 : maxc < 4 ? 2 : 3;
            new1 = make_planar(E.img[0], depth);
            if (E.has2)
                new2 = make_planar(E.img[1], depth);
            if (new1 && (!E.has2 || new2)) {
                dob->do_Gadget.GadgetRender = new1;
                dob->do_Gadget.SelectRender = new2;
                dob->do_Gadget.Flags = (oldflags & ~GFLG_GADGHIGHBITS) | GFLG_GADGIMAGE |
                                       (new2 ? GFLG_GADGHIMAGE : GFLG_GADGHCOMP);
                dob->do_Gadget.Width = E.w;
                dob->do_Gadget.Height = E.h;
            }
        } else
            strcpy(msg, " Old-style image kept: more than 8 colours used.");
    }
    if (E.hastool)
        dob->do_DefaultTool = E.deftool[0] ? (STRPTR)E.deftool : NULL;
    else if (E.type != dob->do_Type)
        dob->do_DefaultTool = NULL;     /* e.g. a tool made into a drawer */
    if (E.type == WBTOOL)
        dob->do_StackSize = E.stack;
    dob->do_ToolTypes = E.ntt ? newtt : NULL;

    /* Type: drawer-like icons (disk, drawer, trashcan) carry the drawer window
       data, the others must not. */
    oldtype = dob->do_Type;
    olddd = dob->do_DrawerData;
    dob->do_Type = E.type;
    if (E.type == WBDISK || E.type == WBDRAWER || E.type == WBGARBAGE) {
        if (!olddd && (newdd = AllocVec(sizeof(struct DrawerData), MEMF_CLEAR))) {
            newdd->dd_NewWindow.LeftEdge = 50;
            newdd->dd_NewWindow.TopEdge = 50;
            newdd->dd_NewWindow.Width = 400;
            newdd->dd_NewWindow.Height = 150;
            newdd->dd_NewWindow.DetailPen = (UBYTE)-1;
            newdd->dd_NewWindow.BlockPen = (UBYTE)-1;
            newdd->dd_Flags = DDFLAGS_SHOWDEFAULT;
            newdd->dd_ViewModes = DDVM_BYDEFAULT;
            dob->do_DrawerData = newdd;
        }
    } else
        dob->do_DrawerData = NULL;

    /* Without PreserveOldIconImages=FALSE icon.library writes back the planar
       image it loaded, not the one we put in do_Gadget. */
    ok = PutIconTags(E.path, dob, ICONPUTA_NotifyWorkbench, TRUE,
                     ICONPUTA_PreserveOldIconImages, (ULONG)(new1 == NULL),
                     ICONPUTA_DropNewIconToolTypes, TRUE,
                     TAG_END);
    dob->do_ToolTypes = oldtt;
    dob->do_Type = oldtype;
    dob->do_DrawerData = olddd;
    if (newdd)
        FreeVec(newdd);

    dob->do_Gadget.GadgetRender = old1;
    dob->do_Gadget.SelectRender = old2;
    dob->do_Gadget.Flags = oldflags;
    dob->do_Gadget.Width = oldw;
    dob->do_Gadget.Height = oldh;
    dob->do_DefaultTool = oldtool;
    FreeDiskObject(dob);
    if (new1) FreeVec(new1);
    if (new2) FreeVec(new2);

    if (ok) {
        E.dirty = FALSE;
        sprintf(estatus, "Saved.%s", msg);
        set_estatus(estatus);
    } else {
        char e[60];
        Fault(IoErr(), NULL, e, sizeof(e));
        sprintf(msg, "Not saved: %s", e);
        set_estatus(msg);
    }
    return ok;
}

/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Tool types */

static void tt_build_list(void)
{
    struct Node *n;
    LONG i;

    if (ew)
        SetGadgetAttrs((struct Gadget *)g_tt, ew, NULL, LISTBROWSER_Labels, ~0UL, TAG_END);
    while ((n = RemHead(&ttlist)))
        FreeListBrowserNode(n);
    for (i = 0; i < E.ntt; i++)
        if ((n = AllocListBrowserNode(1, LBNA_Column, 0, LBNCA_Text, (ULONG)E.tt[i], TAG_END)))
            AddTail(&ttlist, n);
    if (ew)
        SetGadgetAttrs((struct Gadget *)g_tt, ew, NULL,
                       LISTBROWSER_Labels, (ULONG)&ttlist,
                       LISTBROWSER_Selected, (ULONG)E.ttsel,
                       LISTBROWSER_MakeVisible, (ULONG)(E.ttsel >= 0 ? E.ttsel : 0),
                       TAG_END);
}

static void tt_show_selected(void)
{
    if (ew)
        SetGadgetAttrs((struct Gadget *)g_ttstr, ew, NULL, STRINGA_TextVal,
                       (ULONG)(E.ttsel >= 0 && E.ttsel < E.ntt ? E.tt[E.ttsel] : ""), TAG_END);
}

/* The edit line was confirmed: replace the selected line, or add one. */
static void tt_from_string(void)
{
    STRPTR s = NULL;
    char *copy;

    GetAttr(STRINGA_TextVal, g_ttstr, (ULONG *)&s);
    if (!s)
        return;
    if (E.ttsel >= 0 && E.ttsel < E.ntt && !strcmp(E.tt[E.ttsel], s))
        return;                             /* unchanged */
    if (!(copy = AllocVec(strlen(s) + 1, MEMF_ANY)))
        return;
    strcpy(copy, s);
    if (E.ttsel >= 0 && E.ttsel < E.ntt) {
        FreeVec(E.tt[E.ttsel]);
        E.tt[E.ttsel] = copy;
    } else if (E.ntt < MAXTT && *copy) {
        E.tt[E.ntt] = copy;
        E.ttsel = E.ntt++;
    } else {
        FreeVec(copy);
        return;
    }
    E.dirty = TRUE;
    tt_build_list();
}

static void tt_new(void)
{
    char *copy;
    if (E.ntt >= MAXTT || !(copy = AllocVec(1, MEMF_CLEAR)))
        return;
    E.tt[E.ntt] = copy;
    E.ttsel = E.ntt++;
    E.dirty = TRUE;
    tt_build_list();
    tt_show_selected();
    if (ew)
        ActivateLayoutGadget((struct Gadget *)g_group, ew, NULL, (ULONG)g_ttstr);
}

static void tt_delete(void)
{
    LONG i;
    if (E.ttsel < 0 || E.ttsel >= E.ntt)
        return;
    FreeVec(E.tt[E.ttsel]);
    for (i = E.ttsel; i < E.ntt - 1; i++)
        E.tt[i] = E.tt[i + 1];
    E.ntt--;
    if (E.ttsel >= E.ntt)
        E.ttsel = E.ntt - 1;
    E.dirty = TRUE;
    tt_build_list();
    tt_show_selected();
}

/* ------------------------------------------------------------------ */
/* Brushes */

/* Change the icon size: both images are cropped or padded with colour 0. */
static BOOL resize_icon(LONG w, LONG h)
{
    UBYTE *n[2], *u;
    LONG k, y, cw = w < E.w ? w : E.w;

    n[0] = AllocVec(w * h, MEMF_CLEAR);
    n[1] = AllocVec(w * h, MEMF_CLEAR);
    u = AllocVec(w * h, MEMF_CLEAR);
    if (!n[0] || !n[1] || !u) {
        if (n[0]) FreeVec(n[0]);
        if (n[1]) FreeVec(n[1]);
        if (u) FreeVec(u);
        return FALSE;
    }
    for (k = 0; k < 2; k++) {
        for (y = 0; y < h && y < E.h; y++)
            CopyMem(E.img[k] + y * E.w, n[k] + y * w, cw);
        FreeVec(E.img[k]);
        E.img[k] = n[k];
    }
    FreeVec(E.undo);
    E.undo = u;
    E.canundo = FALSE;
    E.w = w;
    E.h = h;
    E.dirty = TRUE;
    return TRUE;
}

/* ASL file requester; fills brushpath.  FALSE if cancelled. */
static BOOL file_request(BOOL save)
{
    struct FileRequester *fr;
    BOOL ok = FALSE;
    char drawer[512], file[108];

    if (!AslBase && !(AslBase = OpenLibrary("asl.library", 38))) {
        set_estatus("asl.library is missing.");
        return FALSE;
    }
    strcpy(drawer, brushpath);
    *PathPart(drawer) = 0;
    strncpy(file, FilePart(brushpath), sizeof(file) - 1);
    file[sizeof(file) - 1] = 0;
    fr = AllocAslRequestTags(ASL_FileRequest,
                             ASLFR_Window, (ULONG)ew,
                             ASLFR_TitleText, (ULONG)(save ? "Save brush as ILBM" : "Load ILBM brush"),
                             ASLFR_DoSaveMode, (ULONG)save,
                             ASLFR_InitialDrawer, (ULONG)drawer,
                             ASLFR_InitialFile, (ULONG)file,
                             TAG_END);
    if (!fr)
        return FALSE;
    if (AslRequestTags(fr, TAG_END) && fr->fr_File && *fr->fr_File) {
        strncpy(brushpath, fr->fr_Drawer, sizeof(brushpath) - 1);
        brushpath[sizeof(brushpath) - 1] = 0;
        ok = AddPart(brushpath, fr->fr_File, sizeof(brushpath));
    }
    FreeAslRequest(fr);
    return ok;
}

static void export_brush(void)
{
    const char *err;
    char msg[120];

    if (!file_request(TRUE))
        return;
    SetAttrs(ewin, WA_BusyPointer, TRUE, TAG_END);
    err = ilbm_save(brushpath, E.img[E.which], E.w, E.h, E.pal, E.ncol, E.transparent);
    SetAttrs(ewin, WA_BusyPointer, FALSE, TAG_END);
    snprintf(msg, sizeof(msg), err ? "%s: %s" : "Saved %s image as %s.",
             err ? brushpath : (E.which ? "selected" : "normal"), err ? err : brushpath);
    set_estatus(msg);
}

static void import_brush(void)
{
    UBYTE *data = NULL, bpal[256 * 3];
    LONG w, h, bn = 0, tcol, i, oldn = E.ncol, map[256];
    const char *err;
    char msg[120];

    if (!file_request(FALSE))
        return;
    err = ilbm_load(brushpath, MAXW, MAXH, &data, &w, &h, bpal, &bn, &tcol);
    if (err) {
        snprintf(msg, sizeof(msg), "%s: %s", FilePart(brushpath), err);
        set_estatus(msg);
        return;
    }
    if (w != E.w || h != E.h) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"IconFix",
            (UBYTE *)"The brush is %ldx%ld, the icon %ldx%ld.\nResize the icon to the brush?",
            (UBYTE *)"Resize|Cancel" };
        if (!EasyRequest(ew, &es, NULL, w, h, (LONG)E.w, (LONG)E.h) || !resize_icon(w, h)) {
            FreeVec(data);
            return;
        }
    } else
        save_undo();

    /* Map brush colours into the icon palette (adding where there is room).
       Colour 0 stays reserved for transparency when that is on. */
    for (i = 0; i < bn; i++) {
        if (i == tcol) {
            map[i] = 0;
            continue;
        }
        map[i] = find_colour(bpal[i * 3], bpal[i * 3 + 1], bpal[i * 3 + 2]);
        if (map[i] == 0 && E.transparent && tcol >= 0) {
            /* an opaque brush colour equal to the transparent one: give it its own entry */
            if (E.ncol < 256) {
                CopyMem(&bpal[i * 3], &E.pal[E.ncol * 3], 3);
                map[i] = E.ncol++;
            }
        }
    }
    for (i = 0; i < w * h; i++)
        E.img[E.which][i] = data[i] < bn ? map[data[i]] : 0;
    FreeVec(data);
    if (tcol >= 0)
        E.transparent = TRUE;
    for (i = oldn; i < E.ncol; i++)
        obtain_pen(i);
    E.dirty = TRUE;
    show_which();
    if (ew)
        SetGadgetAttrs((struct Gadget *)g_trans, ew, NULL, GA_Selected, (ULONG)E.transparent, TAG_END);
    refresh(g_canvas);
    refresh(g_swatch);
    snprintf(msg, sizeof(msg), "Loaded %s (%ldx%ld), palette now %ld colours.",
             FilePart(brushpath), (long)w, (long)h, (long)E.ncol);
    set_estatus(msg);
}

/* ------------------------------------------------------------------ */

static Object *tool_button(const char *text, ULONG id, BOOL sel)
{
    return ButtonObject, GA_ID, id, GA_RelVerify, TRUE, GA_Text, (ULONG)text,
        BUTTON_PushButton, TRUE, GA_Selected, sel, End;
}

static Object *rgb_slider(ULONG id, ULONG level)
{
    return SliderObject, GA_ID, id, GA_RelVerify, TRUE,
        SLIDER_Min, 0, SLIDER_Max, 255, SLIDER_Level, level,
        SLIDER_Orientation, SLIDER_HORIZONTAL, End;
}

static Object *labelled(Object *child, const char *text)
{
    return LayoutObject,
        LAYOUT_AddChild, (ULONG)child,
        CHILD_Label, (ULONG)(LabelObject, LABEL_Text, (ULONG)text, End),
        End;
}

static BOOL build_window(void)
{
    Object *canvasgroup, *ttgroup, *left, *tools, *palgroup, *icongroup, *right, *bottom, *top;

    g_canvas = SpaceObject, GA_ID, E_CANVAS, GA_ReadOnly, TRUE,
        SPACE_MinWidth, 200, SPACE_MinHeight, 110,
        SPACE_RenderHook, (ULONG)&hook_canvas, End;
    canvasgroup = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)"Image",
        LAYOUT_AddChild, (ULONG)g_canvas,
        End;

    g_tt = ListBrowserObject, GA_ID, E_TT, GA_RelVerify, TRUE,
        LISTBROWSER_ShowSelected, TRUE,
        LISTBROWSER_Labels, (ULONG)&ttlist,
        End;
    g_ttstr = StringObject, GA_ID, E_TTSTR, GA_RelVerify, TRUE,
        STRINGA_MaxChars, 255, STRINGA_TextVal, (ULONG)"", End;
    ttgroup = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)"Tool types",
        LAYOUT_AddChild, (ULONG)g_tt,
        CHILD_MinHeight, 44,
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_AddChild, (ULONG)g_ttstr,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_TTNEW, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"New", End),
            CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_TTDEL, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Remove", End),
            CHILD_WeightedWidth, 0,
            End),
        CHILD_WeightedHeight, 0,
        End;
    left = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_AddChild, (ULONG)canvasgroup,
        CHILD_WeightedHeight, 75,
        LAYOUT_AddChild, (ULONG)ttgroup,
        CHILD_WeightedHeight, 25,
        End;

    g_pencil = tool_button("Pencil", E_PENCIL, TRUE);
    g_fill = tool_button("Fill", E_FILL, FALSE);
    g_pick = tool_button("Pick", E_PICK, FALSE);
    g_line = tool_button("Line", E_LINE, FALSE);
    g_box = tool_button("Box", E_BOX, FALSE);
    g_fbox = tool_button("Filled", E_FBOX, FALSE);
    g_circ = tool_button("Circle", E_CIRC, FALSE);
    g_fcirc = tool_button("Filled circle", E_FCIRC, FALSE);
    g_which = ButtonObject, GA_ID, E_WHICH, GA_RelVerify, TRUE, GA_Text, (ULONG)whichtext, End;
    tools = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)"Tools",
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)g_pencil,
            LAYOUT_AddChild, (ULONG)g_line,
            LAYOUT_AddChild, (ULONG)g_box,
            LAYOUT_AddChild, (ULONG)g_fbox,
            End),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)g_circ,
            LAYOUT_AddChild, (ULONG)g_fcirc,
            End),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)g_fill,
            LAYOUT_AddChild, (ULONG)g_pick,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_UNDO, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Undo", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_CLEAR, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Clear", End),
            End),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_FLIPH, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Flip H", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_FLIPV, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Flip V", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SHL, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"<", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SHR, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)">", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SHU, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"^", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SHD, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"v", End),
            End),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_AddChild, (ULONG)g_which,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_COPYOTHER, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Copy to other", End),
            CHILD_WeightedWidth, 0,
            End),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_LOADBRUSH, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Load brush...", End),
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SAVEBRUSH, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Save brush...", End),
            End),
        End;

    g_swatch = SpaceObject, GA_ID, E_SWATCH, GA_ReadOnly, TRUE,
        SPACE_MinWidth, 192, SPACE_MinHeight, 40,
        SPACE_RenderHook, (ULONG)&hook_swatch, End;
    g_red = rgb_slider(E_RED, E.pal[E.cur * 3]);
    g_green = rgb_slider(E_GREEN, E.pal[E.cur * 3 + 1]);
    g_blue = rgb_slider(E_BLUE, E.pal[E.cur * 3 + 2]);
    g_trans = CheckBoxObject, GA_ID, E_TRANS, GA_RelVerify, TRUE,
        GA_Text, (ULONG)"Colour 0 transparent", GA_Selected, E.transparent, End;
    palgroup = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)"Palette",
        LAYOUT_AddChild, (ULONG)g_swatch,
        LAYOUT_AddChild, (ULONG)labelled(g_red, "R"),
        LAYOUT_AddChild, (ULONG)labelled(g_green, "G"),
        LAYOUT_AddChild, (ULONG)labelled(g_blue, "B"),
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_ADDCOL, GA_RelVerify, TRUE,
                                     GA_Text, (ULONG)"Add colour", End),
            CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, (ULONG)g_trans,
            End),
        End;

    g_deftool = StringObject, GA_ID, E_DEFTOOL, GA_RelVerify, TRUE,
        STRINGA_MaxChars, 255, STRINGA_TextVal, (ULONG)E.deftool,
        GA_Disabled, !E.hastool, End;
    g_stack = IntegerObject, GA_ID, E_STACK, GA_RelVerify, TRUE,
        INTEGER_Number, E.stack, INTEGER_Minimum, 0, INTEGER_Maximum, 0x7fffffff,
        INTEGER_MaxChars, 10, GA_Disabled, E.type != WBTOOL, End;
    g_type = ChooserObject, GA_ID, E_TYPE, GA_RelVerify, TRUE,
        CHOOSER_PopUp, TRUE,
        CHOOSER_LabelArray, (ULONG)type_labels,
        CHOOSER_Selected, (ULONG)(E.type >= WBDISK && E.type <= WBAPPICON ? E.type - 1 : WBPROJECT - 1),
        End;
    g_planar = CheckBoxObject, GA_ID, E_PLANAR, GA_RelVerify, TRUE,
        GA_Text, (ULONG)"Update old-style image", GA_Selected, E.updplanar, End;
    icongroup = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)"Icon",
        LAYOUT_AddChild, (ULONG)labelled(g_type, "Type"),
        LAYOUT_AddChild, (ULONG)labelled(g_deftool, "Default tool"),
        LAYOUT_AddChild, (ULONG)labelled(g_stack, "Stack"),
        LAYOUT_AddChild, (ULONG)g_planar,
        End;

    right = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_AddChild, (ULONG)tools, CHILD_WeightedHeight, 0,
        LAYOUT_AddChild, (ULONG)palgroup,
        LAYOUT_AddChild, (ULONG)icongroup, CHILD_WeightedHeight, 0,
        End;

    g_estatus = ButtonObject, GA_ReadOnly, TRUE, GA_Text, (ULONG)estatus,
        BUTTON_Justification, BCJ_LEFT, BUTTON_BevelStyle, BVS_FIELD, End;
    bottom = LayoutObject,
        LAYOUT_AddChild, (ULONG)g_estatus,
        LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_SAVE, GA_RelVerify, TRUE,
                                 GA_Text, (ULONG)"Save", End),
        CHILD_WeightedWidth, 0,
        LAYOUT_AddChild, (ULONG)(ButtonObject, GA_ID, E_CANCEL, GA_RelVerify, TRUE,
                                 GA_Text, (ULONG)"Close", End),
        CHILD_WeightedWidth, 0,
        End;

    top = LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_SpaceOuter, TRUE,
        LAYOUT_DeferLayout, TRUE,
        LAYOUT_AddChild, (ULONG)(LayoutObject,
            LAYOUT_AddChild, (ULONG)left, CHILD_WeightedWidth, 60,
            LAYOUT_AddChild, (ULONG)right, CHILD_WeightedWidth, 40,
            End),
        LAYOUT_AddChild, (ULONG)bottom, CHILD_WeightedHeight, 0,
        End;
    if (!top)
        return FALSE;
    g_group = top;          /* root layout, for ActivateLayoutGadget() */

    ewin = WindowObject,
        WA_Title, (ULONG)E.path,
        WA_PubScreen, (ULONG)escr,
        WA_DragBar, TRUE,
        WA_CloseGadget, TRUE,
        WA_DepthGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_ReportMouse, TRUE,
        WA_RMBTrap, TRUE,
        WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE,
        WA_Width, 560,
        WINDOW_Position, WPOS_CENTERSCREEN,
        WINDOW_Layout, (ULONG)top,
        End;
    return ewin != NULL;
}

BOOL editor_run(struct Screen *scr, const char *path, Object *parentwinobj)
{
    ULONG sigmask = 0, result;
    UWORD code;
    BOOL done = FALSE, saved = FALSE;
    const char *err;
    LONG i;

    memset(&E, 0, sizeof(E));
    for (i = 0; i < 256; i++)
        E.pens[i] = -1;
    ttlist.lh_Head = (struct Node *)&ttlist.lh_Tail;
    ttlist.lh_Tail = NULL;
    ttlist.lh_TailPred = (struct Node *)&ttlist.lh_Head;
    escr = scr;
    ecm = scr->ViewPort.ColorMap;
    edri = GetScreenDrawInfo(scr);
    *(APTR *)&hook_canvas.h_Entry = (APTR)erender_func;
    *(APTR *)&hook_swatch.h_Entry = (APTR)erender_func;
    estatus[0] = 0;
    if (parentwinobj)
        SetAttrs(parentwinobj, WA_BusyPointer, TRUE, TAG_END);

    if ((err = load(path))) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"IconFix",
                                 (UBYTE *)"%s:\n%s", (UBYTE *)"OK" };
        EasyRequest(NULL, &es, NULL, (ULONG)path, (ULONG)err);
        goto out;
    }
    for (i = 0; i < E.ncol; i++)
        obtain_pen(i);
    E.cur = E.ncol > 1 ? 1 : 0;
    E.ttsel = -1;
    tt_build_list();
    if (!brushpath[0] && strlen(path) + 5 < sizeof(brushpath))
        sprintf(brushpath, "%s.iff", path);       /* default brush name next to the icon */
    show_which();
    colour_status();

    if (!build_window() || !(ew = (struct Window *)DoMethod(ewin, WM_OPEN, NULL)))
        goto out;
    GetAttr(WINDOW_SigMask, ewin, &sigmask);

    while (!done) {
        ULONG sig = Wait(sigmask | SIGBREAKF_CTRL_C);
        if (sig & SIGBREAKF_CTRL_C)
            break;
        while ((result = DoMethod(ewin, WM_HANDLEINPUT, (ULONG)&code)) != WMHI_LASTMSG) {
            switch (result & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                done = TRUE;
                break;
            case WMHI_MOUSEBUTTONS:
                EDBG("button code=%ld at %ld,%ld tool=%ld zoom=%ld o=%ld,%ld", (long)code,
                     (long)ew->MouseX, (long)ew->MouseY, (long)E.tool, (long)E.zoom,
                     (long)E.ox, (long)E.oy);
                if (code == SELECTDOWN || code == MENUDOWN)
                    mouse_down(ew->MouseX, ew->MouseY, code == MENUDOWN);
                else if (code == SELECTUP || code == MENUUP) {
                    if (E.shaping) {
                        LONG x, y;
                        to_pixel_clamped(ew->MouseX, ew->MouseY, &x, &y);
                        shape_preview(x, y);    /* the shape stays where released */
                        E.shaping = FALSE;
                    }
                    E.painting = FALSE;
                }
                break;
            case WMHI_MOUSEMOVE:
                mouse_move(ew->MouseX, ew->MouseY);
                break;
            case WMHI_GADGETUP:
                EDBG("gadgetup %ld", (long)(result & WMHI_GADGETMASK));
                switch (result & WMHI_GADGETMASK) {
                case E_PENCIL: set_tool(T_PENCIL); break;
                case E_FILL:   set_tool(T_FILL); break;
                case E_PICK:   set_tool(T_PICK); break;
                case E_LINE:   set_tool(T_LINE); break;
                case E_BOX:    set_tool(T_BOX); break;
                case E_FBOX:   set_tool(T_FBOX); break;
                case E_CIRC:   set_tool(T_CIRC); break;
                case E_FCIRC:  set_tool(T_FCIRC); break;
                case E_CLEAR: case E_FLIPH: case E_FLIPV:
                case E_SHL: case E_SHR: case E_SHU: case E_SHD:
                    image_op(result & WMHI_GADGETMASK);
                    break;
                case E_UNDO:
                    if (E.canundo) {
                        LONG k, size = E.w * E.h;
                        UBYTE *a = E.img[E.undowhich], t;
                        for (k = 0; k < size; k++) {
                            t = a[k]; a[k] = E.undo[k]; E.undo[k] = t;
                        }
                        if (E.which != E.undowhich) {
                            E.which = E.undowhich;
                            show_which();
                        }
                        E.dirty = TRUE;
                        refresh(g_canvas);
                    }
                    break;
                case E_WHICH:
                    E.which = !E.which;
                    if (E.which && !E.has2) {
                        CopyMem(E.img[0], E.img[1], E.w * E.h);
                        E.has2 = TRUE;
                        E.dirty = TRUE;
                        set_estatus("New selected image (a copy of the normal one).");
                    }
                    show_which();
                    refresh(g_canvas);
                    break;
                case E_RED: case E_GREEN: case E_BLUE: {
                    ULONG lv = 0;
                    LONG k = (result & WMHI_GADGETMASK) - E_RED;
                    GetAttr(SLIDER_Level, k == 0 ? g_red : k == 1 ? g_green : g_blue, &lv);
                    E.pal[E.cur * 3 + k] = lv;
                    obtain_pen(E.cur);
                    E.dirty = TRUE;
                    refresh(g_canvas);
                    refresh(g_swatch);
                    colour_status();
                    break;
                }
                case E_ADDCOL:
                    if (E.ncol < 256) {
                        CopyMem(&E.pal[E.cur * 3], &E.pal[E.ncol * 3], 3);
                        obtain_pen(E.ncol);
                        E.ncol++;
                        E.dirty = TRUE;
                        select_colour(E.ncol - 1);
                    }
                    break;
                case E_TRANS: {
                    ULONG s = 0;
                    GetAttr(GA_Selected, g_trans, &s);
                    E.transparent = s != 0;
                    E.dirty = TRUE;
                    refresh(g_canvas);
                    break;
                }
                case E_PLANAR: {
                    ULONG s = 0;
                    GetAttr(GA_Selected, g_planar, &s);
                    E.updplanar = s != 0;
                    break;
                }
                case E_DEFTOOL:
                case E_STACK:
                    E.dirty = TRUE;
                    break;
                case E_TT: {
                    ULONG sel = (ULONG)-1;
                    GetAttr(LISTBROWSER_Selected, g_tt, &sel);
                    E.ttsel = (LONG)sel;
                    tt_show_selected();
                    break;
                }
                case E_TTSTR:
                    tt_from_string();
                    break;
                case E_TTNEW:
                    tt_new();
                    break;
                case E_TTDEL:
                    tt_delete();
                    break;
                case E_COPYOTHER: {
                    int other = !E.which;
                    CopyMem(E.img[other], E.undo, E.w * E.h);   /* undo restores the target */
                    E.undowhich = other;
                    E.canundo = TRUE;
                    CopyMem(E.img[E.which], E.img[other], E.w * E.h);
                    E.has2 = TRUE;
                    E.dirty = TRUE;
                    set_estatus(E.which ? "Selected image copied to the normal image."
                                        : "Normal image copied to the selected image.");
                    break;
                }
                case E_TYPE: {
                    ULONG sel = 0;
                    GetAttr(CHOOSER_Selected, g_type, &sel);
                    E.type = (UBYTE)(sel + 1);
                    E.hastool = E.type == WBTOOL || E.type == WBPROJECT;
                    SetGadgetAttrs((struct Gadget *)g_deftool, ew, NULL, GA_Disabled, (ULONG)!E.hastool, TAG_END);
                    SetGadgetAttrs((struct Gadget *)g_stack, ew, NULL, GA_Disabled, (ULONG)(E.type != WBTOOL), TAG_END);
                    E.dirty = TRUE;
                    set_estatus(E.type == WBDISK ? "Disk icons belong in a volume's root as Disk.info." :
                                E.type == WBGARBAGE ? "Trashcan icons go with a trashcan drawer." :
                                E.type >= WBDEVICE ? "Device, Kick and AppIcon types are not normally saved on disk." :
                                "Type changed; Save to keep it.");
                    break;
                }
                case E_LOADBRUSH:
                    import_brush();
                    break;
                case E_SAVEBRUSH:
                    export_brush();
                    break;
                case E_SAVE:
                    if (E.ttsel >= 0)
                        tt_from_string();   /* an edit line not yet confirmed with Return */
                    if (save())
                        saved = TRUE;
                    break;
                case E_CANCEL:
                    done = TRUE;
                    break;
                }
                break;
            }
            if (done && E.dirty) {
                struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"IconFix",
                                         (UBYTE *)"Discard the changes to\n%s?",
                                         (UBYTE *)"Discard|Keep editing" };
                if (!EasyRequest(ew, &es, NULL, (ULONG)E.path))
                    done = FALSE;
            }
        }
    }

out:
    if (ewin)
        DisposeObject(ewin);
    ewin = NULL;
    ew = NULL;
    release_pens();
    if (E.img[0]) FreeVec(E.img[0]);
    if (E.img[1]) FreeVec(E.img[1]);
    if (E.undo) FreeVec(E.undo);
    {
        struct Node *n;
        while ((n = RemHead(&ttlist)))
            FreeListBrowserNode(n);
    }
    for (i = 0; i < E.ntt; i++)
        FreeVec(E.tt[i]);
    if (AslBase) {
        CloseLibrary(AslBase);
        AslBase = NULL;
    }
    if (edri)
        FreeScreenDrawInfo(scr, edri);
    edri = NULL;
    if (parentwinobj)
        SetAttrs(parentwinobj, WA_BusyPointer, FALSE, TAG_END);
    return saved;
}
