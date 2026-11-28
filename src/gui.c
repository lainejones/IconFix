/*
 * gui.c - IconFix viewer (ReAction, AmigaOS 3.2 / 3.1.4 classes)
 *
 * Browse a drawer, see each icon's format, preview it "as it is" (as
 * Workbench draws it now) and "after Fix" (with the MagicWB colour image),
 * and fix or undo selected icons.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <graphics/gfx.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <utility/hooks.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/listbrowser.h>
#include <gadgets/space.h>
#include <gadgets/getfile.h>
#include <gadgets/checkbox.h>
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
#include <proto/listbrowser.h>
#include <proto/space.h>
#include <proto/getfile.h>
#include <proto/checkbox.h>
#include <proto/label.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "conv.h"
#include "gui.h"
#include "editor.h"

/* The ReAction macros (ButtonObject ... End) hide NewObject's closing
   parenthesis inside "End", which the inline NewObject() macro cannot see.
   Use amiga.lib's varargs NewObject() (prototype in clib/intuition_protos.h). */
#undef NewObject

#ifdef DEBUGLOG
void dbg(const char *s)
{
    BPTR fh = Open((STRPTR)DEBUGLOG, MODE_READWRITE);
    if (fh) {
        Seek(fh, 0, OFFSET_END);
        Write(fh, (APTR)s, strlen(s));
        Write(fh, (APTR)"\n", 1);
        Close(fh);
    }
}
#define DBG(x) dbg(x)
#else
#define DBG(x)
#endif

/* Class libraries are opened here, not auto-opened, so the CLI part never
   needs them. */
struct Library *WindowBase = NULL, *LayoutBase = NULL, *ButtonBase = NULL,
               *ListBrowserBase = NULL, *SpaceBase = NULL, *GetFileBase = NULL,
               *CheckBoxBase = NULL, *LabelBase = NULL,
               *SliderBase = NULL, *StringBase = NULL, *IntegerBase = NULL,
               *ChooserBase = NULL;

#define PATHMAX 512

enum { G_DRAWER = 1, G_PARENT, G_LIST, G_NOW, G_FIX, G_FIXSEL, G_FIXALL, G_UNDO,
       G_RESCAN, G_OPAQUE, G_EDIT, G_NEWICONS };

struct Item {
    char name[108];
    char kind[12];
    char size[16];
    char status[24];
    BOOL isdir;              /* a directory of that name exists */
    BOOL hasicon;
    UBYTE type;
    struct IconClass ic;
};

static struct Screen *scr;
static struct DrawInfo *dri;
static Object *winobj, *g_drawer, *g_list, *g_now, *g_fix, *g_info1, *g_info2,
              *g_info3, *g_status, *g_opaque, *g_newicons;
static struct Window *win;
static struct List lblist;
static struct Item *items;
static LONG nitems, cur = -1;
static char cur_path[PATHMAX], tmp_path[PATHMAX], title[PATHMAX + 16];
static char info1[120], info2[160], info3[120], status[160];
static BOOL opaque;

/* preview icons */
static struct DiskObject *dob_now, *dob_fix;
static struct DiskObject *show_fix;      /* dob_fix, dob_now or NULL */
static UBYTE *fixb1, *fixb2;

static struct ColumnInfo columns[] = {
    { 36, (STRPTR)"Name", 0 },
    { 19, (STRPTR)"Type", 0 },
    { 16, (STRPTR)"Size", 0 },
    { 29, (STRPTR)"Status", 0 },
    { -1, (STRPTR)~0, (ULONG)-1 }
};

/* ------------------------------------------------------------------ */

static void set_text(Object *o, const char *text)
{
    if (win)
        SetGadgetAttrs((struct Gadget *)o, win, NULL, GA_Text, (ULONG)text, TAG_END);
    else
        SetAttrs(o, GA_Text, (ULONG)text, TAG_END);
}

static void set_status(const char *s)
{
    strncpy(status, s, sizeof(status) - 1);
    set_text(g_status, status);
}

static void busy(BOOL on)
{
    SetAttrs(winobj, WA_BusyPointer, (ULONG)on, TAG_END);
}

static int str_icmp(const char *p, const char *q)
{
    for (;; p++, q++) {
        int c1 = *p, c2 = *q;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2 || !c1)
            return c1 - c2;
    }
}

static int item_cmp(const void *a, const void *b)
{
    return str_icmp(((const struct Item *)a)->name, ((const struct Item *)b)->name);
}

static BOOL item_path(LONG i, char *buf)
{
    strcpy(buf, cur_path);
    return AddPart(buf, items[i].name, PATHMAX);
}

static const char *format_text(const struct IconClass *ic, char *buf)
{
    switch (ic->format) {
    case FMT_PLANAR4:
        sprintf(buf, "Planar, %ld colours (pens 0-3)", (long)ic->colours);
        break;
    case FMT_PLANAR8:
        sprintf(buf, "Planar, %ld colours, no palette", (long)ic->colours);
        break;
    case FMT_COLOUR:
        sprintf(buf, "Colour, %ld colours%s", (long)ic->colours,
                ic->undoable ? " + full planar" : "");
        break;
    case FMT_NEWICON:
        sprintf(buf, "NewIcons, %ld colours", (long)ic->colours);
        break;
    default:
        strcpy(buf, "No image");
    }
    return buf;
}

static void set_item_texts(struct Item *it)
{
    if (!it->hasicon) {
        strcpy(it->kind, "Dir");
        strcpy(it->size, "");
        strcpy(it->status, "(no icon)");
        return;
    }
    strcpy(it->kind, conv_typename(it->type));
    sprintf(it->size, "%ldx%ld", (long)it->ic.width, (long)it->ic.height);
    switch (it->ic.format) {
    case FMT_PLANAR8:
        strcpy(it->status, it->ic.fixable ? "Needs fix"
               : (it->ic.pwidth > CONV_MAXDIM || it->ic.pheight > CONV_MAXDIM) ? "Too big"
               : "Too many pens");
        break;
    case FMT_PLANAR4:
        strcpy(it->status, "OK, 4 cols");
        break;
    case FMT_COLOUR:
        strcpy(it->status, it->ic.undoable ? "Fixed" : "OK, colour");
        break;
    case FMT_NEWICON:
        strcpy(it->status, it->ic.fixable ? "NewIcons: fix" : "OK, NewIcons");
        break;
    default:
        strcpy(it->status, "No image");
    }
}

/* ------------------------------------------------------------------ */
/* Preview */

static void free_preview(void)
{
    if (dob_fix)
        FreeDiskObject(dob_fix);
    if (dob_now)
        FreeDiskObject(dob_now);
    conv_freebufs(&fixb1, &fixb2);
    dob_fix = dob_now = show_fix = NULL;
}

static void refresh_previews(void)
{
    if (win) {
        RefreshGList((struct Gadget *)g_now, win, NULL, 1);
        RefreshGList((struct Gadget *)g_fix, win, NULL, 1);
    }
}

static void load_preview(LONG i)
{
    struct Item *it;
    char fmt[64];

    free_preview();
    info1[0] = info2[0] = info3[0] = 0;
    if (i >= 0 && i < nitems && items[i].hasicon && item_path(i, tmp_path)) {
        it = &items[i];
        dob_now = GetIconTags(tmp_path, ICONGETA_FailIfUnavailable, TRUE,
                              ICONGETA_Screen, (ULONG)scr, TAG_END);
        if (it->ic.format == FMT_PLANAR8 && it->ic.fixable) {
            dob_fix = GetIconTags(tmp_path, ICONGETA_FailIfUnavailable, TRUE,
                                  ICONGETA_RemapIcon, FALSE, TAG_END);
            if (dob_fix && !conv_apply(dob_fix, FALSE, opaque, &fixb1, &fixb2, NULL)
                && LayoutIcon(dob_fix, scr, TAG_END))
                show_fix = dob_fix;
            strcpy(info3, "Uses screen pens 4-7: Fix gives it the MagicWB colours.");
        } else if (it->ic.format == FMT_PLANAR8) {
            show_fix = NULL;
            strcpy(info3, "Uses more pens than the palette has: not fixed.");
        } else {
            show_fix = dob_now;         /* already looks right */
            strcpy(info3, it->ic.format == FMT_PLANAR4 ? "4-colour icon: fine on any Workbench." :
                          it->ic.format == FMT_NEWICON ?
                              (conv_newicons ? "NewIcons: Fix makes it a 3.2 colour icon." :
                                               "NewIcons: tick Include NewIcons to convert it.") :
                          it->ic.format == FMT_COLOUR ? "Colour icon: has its own palette." : "");
        }
        sprintf(info1, "%s, %ldx%ld. %s", it->kind, (long)it->ic.width, (long)it->ic.height,
                format_text(&it->ic, fmt));
        if (it->ic.format == FMT_COLOUR || it->ic.format == FMT_NEWICON)
            sprintf(info1 + strlen(info1), " (planar %ldx%ld)", (long)it->ic.pwidth,
                    (long)it->ic.pheight);
        if (dob_now) {
            if (dob_now->do_DefaultTool && *dob_now->do_DefaultTool)
                snprintf(info2, sizeof(info2), "Default tool: %s", dob_now->do_DefaultTool);
            else if (dob_now->do_Type == WBTOOL)
                snprintf(info2, sizeof(info2), "Stack: %ld", (long)dob_now->do_StackSize);
        }
    } else if (i >= 0 && i < nitems) {
        strcpy(info1, "Drawer without an icon (double-click to open).");
    }
    set_text(g_info1, info1);
    set_text(g_info2, info2);
    set_text(g_info3, info3);
    refresh_previews();
}

/* SPACE_RenderHook: h_Data is 0 for "as it is", 1 for "after Fix". */
static ULONG render_func(struct Hook *h __asm("a0"), Object *o __asm("a2"),
                         struct gpRender *msg __asm("a1"))
{
    struct IBox *box = NULL;
    struct RastPort *rp = msg->gpr_RPort;
    struct DiskObject *dob = h->h_Data ? show_fix : dob_now;
    struct Rectangle r;
    LONG w, ht, x, y, gap = 10;

    DBG("render");
    GetAttr(SPACE_AreaBox, o, (ULONG *)&box);
    if (!box || !rp)
        return 0;
    SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, box->Left, box->Top, box->Left + box->Width - 1, box->Top + box->Height - 1);
    if (!dob)
        return 0;
    if (!GetIconRectangle(rp, dob, NULL, &r, ICONDRAWA_Borderless, TRUE,
                          ICONDRAWA_Frameless, TRUE, TAG_END))
        return 0;
    w = r.MaxX - r.MinX + 1;
    ht = r.MaxY - r.MinY + 1;
    if (w > box->Width || ht > box->Height)
        return 0;                       /* would spill outside the box */
    y = box->Top + (box->Height - ht) / 2;
    if (2 * w + gap <= box->Width) {
        x = box->Left + (box->Width - 2 * w - gap) / 2;
        DrawIconState(rp, dob, NULL, x - r.MinX, y - r.MinY, IDS_NORMAL,
                      ICONDRAWA_Borderless, TRUE, ICONDRAWA_Frameless, TRUE,
                      ICONDRAWA_EraseBackground, FALSE, TAG_END);
        DrawIconState(rp, dob, NULL, x + w + gap - r.MinX, y - r.MinY, IDS_SELECTED,
                      ICONDRAWA_Borderless, TRUE, ICONDRAWA_Frameless, TRUE,
                      ICONDRAWA_EraseBackground, FALSE, TAG_END);
    } else {
        x = box->Left + (box->Width - w) / 2;
        DrawIconState(rp, dob, NULL, x - r.MinX, y - r.MinY, IDS_NORMAL,
                      ICONDRAWA_Borderless, TRUE, ICONDRAWA_Frameless, TRUE,
                      ICONDRAWA_EraseBackground, FALSE, TAG_END);
    }
    return 0;
}

static struct Hook hook_now = { { NULL, NULL }, NULL, NULL, (APTR)0 };
static struct Hook hook_fix = { { NULL, NULL }, NULL, NULL, (APTR)1 };

/* ------------------------------------------------------------------ */
/* Drawer scanning */

static void free_list(void)
{
    struct Node *n;
    if (win)
        SetGadgetAttrs((struct Gadget *)g_list, win, NULL, LISTBROWSER_Labels, ~0UL, TAG_END);
    while ((n = RemHead(&lblist)))
        FreeListBrowserNode(n);
    if (items)
        FreeVec(items);
    items = NULL;
    nitems = 0;
}

static BOOL add_item(LONG *cap, const char *name, BOOL isdir, BOOL hasicon)
{
    LONG i;
    for (i = 0; i < nitems; i++) {
        if (!str_icmp(items[i].name, name)) {
            items[i].isdir |= isdir;
            items[i].hasicon |= hasicon;
            return TRUE;
        }
    }
    if (nitems == *cap) {
        LONG ncap = *cap ? *cap * 2 : 64;
        struct Item *n = AllocVec(ncap * sizeof(struct Item), MEMF_CLEAR);
        if (!n)
            return FALSE;
        if (items) {
            CopyMem(items, n, nitems * sizeof(struct Item));
            FreeVec(items);
        }
        items = n;
        *cap = ncap;
    }
    memset(&items[nitems], 0, sizeof(struct Item));
    strncpy(items[nitems].name, name, sizeof(items[0].name) - 1);
    items[nitems].isdir = isdir;
    items[nitems].hasicon = hasicon;
    nitems++;
    return TRUE;
}

/* (Re)read cur_path into the list.  keep >= 0 re-selects that line. */
static void scan(LONG keep)
{
    BPTR lock;
    struct FileInfoBlock *fib;
    LONG cap = 0, i, nfix = 0, nicons = 0;
    char buf[160];

    DBG("scan: busy");
    busy(TRUE);
    free_preview();
    DBG("scan: free_list");
    free_list();
    DBG("scan: reading");
    cur = -1;

    lock = Lock(cur_path, SHARED_LOCK);
    if (lock) {
        if (NameFromLock(lock, tmp_path, PATHMAX))
            strcpy(cur_path, tmp_path);
        if ((fib = AllocDosObject(DOS_FIB, NULL))) {
            if (Examine(lock, fib) && fib->fib_DirEntryType > 0) {
                while (ExNext(lock, fib)) {
                    char *n = fib->fib_FileName;
                    LONG len = strlen(n);
                    if (fib->fib_DirEntryType > 0)
                        add_item(&cap, n, TRUE, FALSE);
                    else if (len > 5 && !str_icmp(n + len - 5, ".info")) {
                        n[len - 5] = 0;          /* a bare ".info" is ignored */
                        add_item(&cap, n, FALSE, TRUE);
                    }
                }
            }
            FreeDosObject(DOS_FIB, fib);
        }
        UnLock(lock);
    }

    DBG("scan: classify");
    for (i = 0; i < nitems; i++) {
        struct Item *it = &items[i];
        if (it->hasicon && item_path(i, tmp_path)) {
            struct DiskObject *dob = GetIconTags(tmp_path, ICONGETA_FailIfUnavailable, TRUE,
                                                 ICONGETA_RemapIcon, FALSE, TAG_END);
            if (dob) {
                it->type = dob->do_Type;
                conv_classify(dob, &it->ic);
                FreeDiskObject(dob);
                nicons++;
                if (it->ic.fixable)
                    nfix++;
            } else
                it->hasicon = FALSE;
        }
        set_item_texts(it);
    }
    if (nitems > 1)
        qsort(items, nitems, sizeof(struct Item), item_cmp);

    for (i = 0; i < nitems; i++) {
        struct Node *n = AllocListBrowserNode(4,
                            LBNA_Column, 0, LBNCA_Text, (ULONG)items[i].name,
                            LBNA_Column, 1, LBNCA_Text, (ULONG)items[i].kind,
                            LBNA_Column, 2, LBNCA_Text, (ULONG)items[i].size,
                            LBNA_Column, 3, LBNCA_Text, (ULONG)items[i].status,
                            TAG_END);
        if (n)
            AddTail(&lblist, n);
    }

    DBG("scan: nodes done");
    sprintf(title, "IconFix: %s", cur_path);
    SetAttrs(winobj, WA_Title, (ULONG)title, TAG_END);
    if (win)
        SetGadgetAttrs((struct Gadget *)g_drawer, win, NULL, GETFILE_Drawer, (ULONG)cur_path, TAG_END);

    if (keep >= nitems)
        keep = nitems - 1;
    if (win)
        SetGadgetAttrs((struct Gadget *)g_list, win, NULL,
                       LISTBROWSER_Labels, (ULONG)&lblist,
                       LISTBROWSER_Selected, (ULONG)(keep >= 0 ? keep : -1),
                       LISTBROWSER_MakeVisible, (ULONG)(keep >= 0 ? keep : 0),
                       TAG_END);
    if (!lock)
        sprintf(buf, "Cannot read %s", cur_path);
    else
        sprintf(buf, "%ld icon%s, %ld need%s fixing.", (long)nicons, nicons == 1 ? "" : "s",
                (long)nfix, nfix == 1 ? "s" : "");
    set_status(buf);
    DBG("scan: status set");
    cur = keep;
    load_preview(cur);
    DBG("scan: preview done");
    busy(FALSE);
}

static void go_parent(void)
{
    BPTR lock = Lock(cur_path, SHARED_LOCK), parent;
    if (!lock)
        return;
    if ((parent = ParentDir(lock))) {
        if (NameFromLock(parent, tmp_path, PATHMAX)) {
            strcpy(cur_path, tmp_path);
            UnLock(parent);
            UnLock(lock);
            scan(-1);
            return;
        }
        UnLock(parent);
    }
    UnLock(lock);
}

/* ------------------------------------------------------------------ */
/* Fix / undo */

enum { ACT_FIXSEL, ACT_FIXALL, ACT_UNDO };

static BOOL wanted(LONG i, int act, struct Node *n)
{
    ULONG sel = 0;
    if (act == ACT_FIXALL)
        return items[i].ic.fixable;
    GetListBrowserNodeAttrs(n, LBNA_Selected, (ULONG)&sel, TAG_END);
    if (!sel && i != cur)
        return FALSE;
    return act == ACT_UNDO ? (items[i].ic.format == FMT_COLOUR && items[i].ic.undoable)
                           : items[i].ic.fixable;
}

static void run_action(int act)
{
    struct Node *n;
    LONG i, done = 0, failed = 0, todo = 0, err = 0;
    char buf[160];

    for (i = 0, n = lblist.lh_Head; n->ln_Succ && i < nitems; n = n->ln_Succ, i++)
        if (wanted(i, act, n))
            todo++;
    if (!todo) {
        set_status(act == ACT_UNDO ? "Nothing to undo: select icons shown as \"Fixed\"."
                                   : "Nothing to fix here.");
        return;
    }
    if (act == ACT_FIXALL) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"IconFix",
                                 (UBYTE *)"Fix %ld icons in\n%s?", (UBYTE *)"Fix|Cancel" };
        if (!EasyRequest(win, &es, NULL, todo, (ULONG)cur_path))
            return;
    }
    busy(TRUE);
    for (i = 0, n = lblist.lh_Head; n->ln_Succ && i < nitems; n = n->ln_Succ, i++) {
        struct DiskObject *dob;
        UBYTE *b1 = NULL, *b2 = NULL;
        BOOL ok = FALSE;

        if (!wanted(i, act, n) || !item_path(i, tmp_path))
            continue;
        dob = GetIconTags(tmp_path, ICONGETA_FailIfUnavailable, TRUE,
                          ICONGETA_RemapIcon, FALSE, TAG_END);
        if (dob) {
            if (act == ACT_UNDO)
                ok = PutIconTags(tmp_path, dob, ICONPUTA_DropChunkyIconImage, TRUE,
                                 ICONPUTA_NotifyWorkbench, TRUE, TAG_END);
            else if (!conv_apply(dob, FALSE, opaque, &b1, &b2, NULL))
                ok = PutIconTags(tmp_path, dob, ICONPUTA_NotifyWorkbench, TRUE,
                                 ICONPUTA_DropNewIconToolTypes, TRUE, TAG_END);
            if (!ok)
                err = IoErr();
            FreeDiskObject(dob);
            conv_freebufs(&b1, &b2);
        } else
            err = IoErr();
        if (ok)
            done++;
        else
            failed++;
    }
    busy(FALSE);
    i = cur;
    scan(i);
    sprintf(buf, "%s %ld icon%s", act == ACT_UNDO ? "Undid" : "Fixed", (long)done,
            done == 1 ? "" : "s");
    if (failed) {
        char e[60];
        Fault(err, NULL, e, sizeof(e));
        sprintf(buf + strlen(buf), ", %ld failed (%s)", (long)failed, e);
    }
    strcat(buf, ".");
    set_status(buf);
}

/* ------------------------------------------------------------------ */

static void edit_current(void)
{
    if (cur < 0 || cur >= nitems || !items[cur].hasicon) {
        set_status("Select an icon to edit.");
        return;
    }
    if (!item_path(cur, tmp_path))
        return;
    free_preview();                     /* the editor may rewrite the icon */
    if (editor_run(scr, tmp_path, winobj))
        scan(cur);
    else
        load_preview(cur);
}

static BOOL open_libs(void)
{
    WindowBase = OpenLibrary("window.class", 44);
    LayoutBase = OpenLibrary("gadgets/layout.gadget", 44);
    ButtonBase = OpenLibrary("gadgets/button.gadget", 44);
    ListBrowserBase = OpenLibrary("gadgets/listbrowser.gadget", 44);
    SpaceBase = OpenLibrary("gadgets/space.gadget", 44);
    GetFileBase = OpenLibrary("gadgets/getfile.gadget", 44);
    CheckBoxBase = OpenLibrary("gadgets/checkbox.gadget", 44);
    LabelBase = OpenLibrary("images/label.image", 44);
    SliderBase = OpenLibrary("gadgets/slider.gadget", 44);
    StringBase = OpenLibrary("gadgets/string.gadget", 44);
    IntegerBase = OpenLibrary("gadgets/integer.gadget", 44);
    ChooserBase = OpenLibrary("gadgets/chooser.gadget", 44);
    return WindowBase && LayoutBase && ButtonBase && ListBrowserBase && SpaceBase &&
           GetFileBase && CheckBoxBase && LabelBase && SliderBase && StringBase && IntegerBase && ChooserBase;
}

static void close_libs(void)
{
    struct Library **b[] = { &WindowBase, &LayoutBase, &ButtonBase, &ListBrowserBase,
                             &SpaceBase, &GetFileBase, &CheckBoxBase, &LabelBase,
                             &SliderBase, &StringBase, &IntegerBase, &ChooserBase };
    int i;
    for (i = 0; i < 12; i++)
        if (*b[i]) {
            CloseLibrary(*b[i]);
            *b[i] = NULL;
        }
}

static Object *info_line(char *text)
{
    return ButtonObject,
        GA_ReadOnly, TRUE,
        GA_Text, (ULONG)text,
        BUTTON_Justification, BCJ_LEFT,
        BUTTON_BevelStyle, BVS_NONE,
        BUTTON_Transparent, TRUE,
        End;
}

static Object *preview_box(char *label, struct Hook *hook, ULONG id, Object **out)
{
    return LayoutObject,
        LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
        LAYOUT_BevelStyle, BVS_GROUP,
        LAYOUT_Label, (ULONG)label,
        LAYOUT_AddChild, (ULONG)(*out = SpaceObject,
            GA_ID, id,
            SPACE_MinWidth, 150,
            SPACE_MinHeight, 72,
            SPACE_RenderHook, (ULONG)hook,
            End),
        End;
}

static int __attribute__((noinline)) gui_run(const char *drawer)
{
    ULONG sigmask = 0, result;
    UWORD code;
    BOOL done = FALSE;
    int rc = RETURN_OK;

    /* h_Entry's prototype differs from a register-argument function */
    *(APTR *)&hook_now.h_Entry = (APTR)render_func;
    *(APTR *)&hook_fix.h_Entry = (APTR)render_func;
    lblist.lh_Head = (struct Node *)&lblist.lh_Tail;
    lblist.lh_Tail = NULL;
    lblist.lh_TailPred = (struct Node *)&lblist.lh_Head;

    DBG("start");
    if (!open_libs()) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"IconFix",
            (UBYTE *)"IconFix needs the ReAction classes\n(AmigaOS 3.2 or 3.1.4).", (UBYTE *)"OK" };
        EasyRequest(NULL, &es, NULL);
        close_libs();
        return RETURN_FAIL;
    }
    if (!(scr = LockPubScreen(NULL))) {
        close_libs();
        return RETURN_FAIL;
    }
    DBG("libs+screen ok");
    dri = GetScreenDrawInfo(scr);
    strncpy(cur_path, drawer, PATHMAX - 1);

    /* Built one object at a time (not one nested expression), so a failure
       is easy to find and no half-built tree is passed on. */
    {
        Object *row_drawer, *row_main, *col_preview, *row_buttons, *row_status, *top;
        Object *b_parent, *b_fixsel, *b_fixall, *b_undo, *b_rescan, *b_edit, *lab;

        g_drawer = GetFileObject,
            GA_ID, G_DRAWER,
            GA_RelVerify, TRUE,
            GETFILE_TitleText, (ULONG)"Choose a drawer",
            GETFILE_DrawersOnly, TRUE,
            GETFILE_Drawer, (ULONG)cur_path,
            End;
        DBG("getfile");
        lab = LabelObject, LABEL_Text, (ULONG)"Drawer", End;
        DBG("label");
        b_parent = ButtonObject, GA_ID, G_PARENT, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Parent", End;
        DBG("parent");
        row_drawer = LayoutObject,
            LAYOUT_AddChild, (ULONG)g_drawer,
            CHILD_Label, (ULONG)lab,
            LAYOUT_AddChild, (ULONG)b_parent,
            CHILD_WeightedWidth, 0,
            End;
        DBG("row_drawer");

        g_list = ListBrowserObject,
            GA_ID, G_LIST,
            GA_RelVerify, TRUE,
            LISTBROWSER_ColumnInfo, (ULONG)columns,
            LISTBROWSER_ColumnTitles, TRUE,
            LISTBROWSER_ShowSelected, TRUE,
            LISTBROWSER_MultiSelect, TRUE,
            LISTBROWSER_Labels, (ULONG)&lblist,
            End;
        DBG("list");
        col_preview = LayoutObject,
            LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
            LAYOUT_AddChild, (ULONG)preview_box("As it is", &hook_now, G_NOW, &g_now),
            LAYOUT_AddChild, (ULONG)preview_box("After Fix", &hook_fix, G_FIX, &g_fix),
            End;
        DBG("previews");
        row_main = LayoutObject,
            LAYOUT_AddChild, (ULONG)g_list,
            CHILD_WeightedWidth, 60,
            CHILD_MinWidth, 260,
            CHILD_MinHeight, 120,
            LAYOUT_AddChild, (ULONG)col_preview,
            CHILD_WeightedWidth, 40,
            End;
        DBG("row_main");

        g_info1 = info_line(info1);
        g_info2 = info_line(info2);
        g_info3 = info_line(info3);
        DBG("info");

        b_fixsel = ButtonObject, GA_ID, G_FIXSEL, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Fix selected", End;
        b_fixall = ButtonObject, GA_ID, G_FIXALL, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Fix all", End;
        b_undo = ButtonObject, GA_ID, G_UNDO, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Undo selected", End;
        b_rescan = ButtonObject, GA_ID, G_RESCAN, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Rescan", End;
        b_edit = ButtonObject, GA_ID, G_EDIT, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Edit...", End;
        row_buttons = LayoutObject,
            LAYOUT_EvenSize, TRUE,
            LAYOUT_AddChild, (ULONG)b_edit,
            LAYOUT_AddChild, (ULONG)b_fixsel,
            LAYOUT_AddChild, (ULONG)b_fixall,
            LAYOUT_AddChild, (ULONG)b_undo,
            LAYOUT_AddChild, (ULONG)b_rescan,
            End;
        DBG("buttons");

        g_opaque = CheckBoxObject,
            GA_ID, G_OPAQUE, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Opaque background",
            GA_Selected, FALSE,
            End;
        DBG("checkbox");
        g_status = ButtonObject,
            GA_ReadOnly, TRUE,
            GA_Text, (ULONG)status,
            BUTTON_Justification, BCJ_LEFT,
            BUTTON_BevelStyle, BVS_FIELD,
            End;
        g_newicons = CheckBoxObject,
            GA_ID, G_NEWICONS, GA_RelVerify, TRUE,
            GA_Text, (ULONG)"Include NewIcons",
            GA_Selected, (ULONG)conv_newicons,
            End;
        row_status = LayoutObject,
            LAYOUT_AddChild, (ULONG)g_opaque,
            CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, (ULONG)g_newicons,
            CHILD_WeightedWidth, 0,
            LAYOUT_AddChild, (ULONG)g_status,
            End;
        DBG("status");

        top = LayoutObject,
            LAYOUT_Orientation, LAYOUT_ORIENT_VERT,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, (ULONG)row_drawer,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, (ULONG)row_main,
            LAYOUT_AddChild, (ULONG)g_info1,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, (ULONG)g_info2,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, (ULONG)g_info3,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, (ULONG)row_buttons,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, (ULONG)row_status,
            CHILD_WeightedHeight, 0,
            End;
        DBG("top");

        winobj = top ? WindowObject,
            WA_Title, (ULONG)"IconFix",
            WA_PubScreen, (ULONG)scr,
            WA_DragBar, TRUE,
            WA_CloseGadget, TRUE,
            WA_DepthGadget, TRUE,
            WA_SizeGadget, TRUE,
            WA_Activate, TRUE,
            WA_Width, 600,
            WINDOW_Position, WPOS_CENTERSCREEN,
            WINDOW_Layout, (ULONG)top,
            End : NULL;
    }

    DBG(winobj ? "winobj ok" : "winobj NULL");
    if (!winobj || !(win = (struct Window *)DoMethod(winobj, WM_OPEN, NULL))) {
        rc = RETURN_FAIL;
        goto out;
    }
    DBG("window open");
    GetAttr(WINDOW_SigMask, winobj, &sigmask);
    scan(-1);
    DBG("scanned");

    while (!done) {
        ULONG sig = Wait(sigmask | SIGBREAKF_CTRL_C);
        if (sig & SIGBREAKF_CTRL_C)
            break;
        while ((result = DoMethod(winobj, WM_HANDLEINPUT, (ULONG)&code)) != WMHI_LASTMSG) {
            switch (result & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                done = TRUE;
                break;
            case WMHI_GADGETUP:
                switch (result & WMHI_GADGETMASK) {
                case G_LIST: {
                    ULONG sel = (ULONG)-1, ev = 0;
                    GetAttr(LISTBROWSER_Selected, g_list, &sel);
                    GetAttr(LISTBROWSER_RelEvent, g_list, &ev);
                    if ((LONG)sel >= 0 && (LONG)sel < nitems) {
                        if ((ev & LBRE_DOUBLECLICK) && items[sel].hasicon &&
                            items[sel].type != WBDRAWER && items[sel].type != WBDISK &&
                            items[sel].type != WBGARBAGE) {
                            cur = sel;
                            edit_current();
                        } else if ((ev & LBRE_DOUBLECLICK) && items[sel].isdir) {
                            if (item_path(sel, tmp_path)) {
                                strcpy(cur_path, tmp_path);
                                scan(-1);
                            }
                        } else if ((LONG)sel != cur) {
                            cur = sel;
                            load_preview(cur);
                        }
                    }
                    break;
                }
                case G_DRAWER:
                    if (DoMethod(g_drawer, GFILE_REQUEST, (ULONG)win)) {
                        STRPTR d = NULL;
                        GetAttr(GETFILE_Drawer, g_drawer, (ULONG *)&d);
                        if (d) {
                            strncpy(cur_path, d, PATHMAX - 1);
                            scan(-1);
                        }
                    }
                    break;
                case G_PARENT:
                    go_parent();
                    break;
                case G_EDIT:
                    edit_current();
                    break;
                case G_RESCAN:
                    scan(cur);
                    break;
                case G_FIXSEL:
                    run_action(ACT_FIXSEL);
                    break;
                case G_FIXALL:
                    run_action(ACT_FIXALL);
                    break;
                case G_UNDO:
                    run_action(ACT_UNDO);
                    break;
                case G_NEWICONS: {
                    ULONG s = 0;
                    GetAttr(GA_Selected, g_newicons, &s);
                    conv_newicons = s != 0;
                    scan(cur);
                    break;
                }
                case G_OPAQUE: {
                    ULONG s = 0;
                    GetAttr(GA_Selected, g_opaque, &s);
                    opaque = s != 0;
                    load_preview(cur);
                    break;
                }
                }
                break;
            }
        }
    }

out:
    free_preview();
    if (winobj) {
        free_list();
        DisposeObject(winobj);
    }
    win = NULL;
    if (dri)
        FreeScreenDrawInfo(scr, dri);
    UnlockPubScreen(NULL, scr);
    close_libs();
    return rc;
}

/* Building the ReAction object tree in one nested expression needs more than
   a Shell's default 4 KB stack: run the GUI on its own 32 KB stack when the
   caller's is smaller.  Only statics are used across StackSwap(). */
#define GUI_STACK 32768
static struct StackSwapStruct sss;
static const char *run_drawer;
static int run_rc;
static APTR stackmem;

int gui_main(const char *drawer)
{
    struct Task *me = FindTask(NULL);

    run_drawer = drawer;
    if ((ULONG)me->tc_SPUpper - (ULONG)me->tc_SPLower >= GUI_STACK ||
        !(stackmem = AllocVec(GUI_STACK, MEMF_ANY)))
        return gui_run(drawer);
    sss.stk_Lower = stackmem;
    sss.stk_Upper = (ULONG)stackmem + GUI_STACK;
    sss.stk_Pointer = (APTR)sss.stk_Upper;
    StackSwap(&sss);
    run_rc = gui_run(run_drawer);
    StackSwap(&sss);
    FreeVec(stackmem);
    stackmem = NULL;
    return run_rc;
}
