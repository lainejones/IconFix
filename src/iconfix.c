/*
 * IconFix - give old 8-colour (MagicWB style) planar icons a palette-mapped
 * colour image so they show the right colours on an AmigaOS 3.5+/3.2 Workbench.
 * The planar image is kept, so converted icons still work on 1.3-3.1.
 * Needs icon.library v44+.
 *
 * Dual mode: with FILES it is a CLI tool; with no FILES, with GUI, or from
 * Workbench it opens the ReAction viewer (gui.c).
 *
 *   IconFix FILES/M,ALL/S,DRYRUN=TEST/S,UNDO/S,FORCE/S,OPAQUE/S,NEWICONS/S,PALETTE/K,QUIET/S,GUI/S
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <workbench/icon.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <string.h>
#include <stdio.h>
#include "conv.h"
#include "gui.h"

static const char version[] = "$VER: IconFix " ICONFIX_VERSION " (" ICONFIX_DATE ")";

struct Library *IconBase = NULL;

#define TEMPLATE "FILES/M,ALL/S,DRYRUN=TEST/S,UNDO/S,FORCE/S,OPAQUE/S,NEWICONS/S,PALETTE/K,QUIET/S,GUI/S"
enum { A_FILES, A_ALL, A_DRYRUN, A_UNDO, A_FORCE, A_OPAQUE, A_NEWICONS, A_PALETTE, A_QUIET, A_GUI, A_COUNT };

#define PATHMAX 512

static BOOL o_all, o_dry, o_undo, o_force, o_opaque, o_quiet;
static LONG n_conv, n_skip, n_fail;
static BOOL broken;

/* ------------------------------------------------------------------ */

static BOOL check_break(void)
{
    if (!broken && (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)) {
        PutStr("***Break\n");
        broken = TRUE;
    }
    return broken;
}

static BOOL ends_info(const char *s)
{
    static const char ext[] = ".info";
    LONG n = strlen(s), i;
    if (n < 5)
        return FALSE;
    for (i = 0; i < 5; i++)
        if ((s[n - 5 + i] | 0x20) != ext[i])
            return FALSE;
    return TRUE;
}

static void report(const char *path, const char *what)
{
    if (!o_quiet)
        Printf("%s: %s\n", (LONG)path, (LONG)what);
}

/* path is the object name without ".info" */
static void process_icon(const char *path)
{
    struct DiskObject *dob;
    struct IconClass ic;
    UBYTE *b1 = NULL, *b2 = NULL;
    const char *why;
    LONG ncol = 0;
    char msg[80];

    if (check_break())
        return;
    dob = GetIconTags((STRPTR)path, ICONGETA_FailIfUnavailable, TRUE,
                      ICONGETA_RemapIcon, FALSE, TAG_END);
    if (!dob) {
        n_fail++;
        PrintFault(IoErr(), (STRPTR)path);
        return;
    }
    conv_classify(dob, &ic);

    if (o_undo) {
        if (ic.format != FMT_COLOUR) {
            n_skip++;
            report(path, "no colour image to remove");
        } else if (!ic.undoable) {
            n_skip++;
            report(path, "skipped (colour icon with no matching planar image)");
        } else if (o_dry) {
            n_conv++;
            report(path, "would remove colour image");
        } else if (PutIconTags((STRPTR)path, dob, ICONPUTA_DropChunkyIconImage, TRUE,
                               ICONPUTA_NotifyWorkbench, TRUE, TAG_END)) {
            n_conv++;
            report(path, "colour image removed");
        } else {
            n_fail++;
            PrintFault(IoErr(), (STRPTR)path);
        }
    } else if ((why = conv_apply(dob, o_force, o_opaque, &b1, &b2, &ncol))) {
        n_skip++;
        sprintf(msg, "skipped (%s)", why);
        report(path, msg);
    } else {
        if (ic.format == FMT_NEWICON)
            sprintf(msg, "%s NewIcons (%ldx%ld, %ld colours)",
                    o_dry ? "would convert" : "converted", (long)ic.width, (long)ic.height,
                    (long)ic.colours);
        else
            sprintf(msg, "%s (%ldx%ld, %ld colours%s)", o_dry ? "would convert" : "converted",
                    (long)ic.pwidth, (long)ic.pheight, (long)ncol, b2 ? ", 2 images" : "");
        if (o_dry) {
            n_conv++;
            report(path, msg);
        } else if (PutIconTags((STRPTR)path, dob, ICONPUTA_NotifyWorkbench, TRUE,
                               ICONPUTA_DropNewIconToolTypes, TRUE, TAG_END)) {
            n_conv++;
            report(path, msg);
        } else {
            n_fail++;
            PrintFault(IoErr(), (STRPTR)path);
        }
    }
    FreeDiskObject(dob);
    conv_freebufs(&b1, &b2);
}

/* ------------------------------------------------------------------ */

struct Entry {
    struct Entry *next;
    BOOL isdir;
    char name[1];
};

/* Process the icons in dir whose names (without .info) match pat
   (parsed pattern, or NULL for all).  Recurses into subdirectories if ALL. */
static void scan_dir(const char *dir, const char *pat)
{
    BPTR lock;
    struct FileInfoBlock *fib;
    struct Entry *list = NULL, **tail = &list, *e;
    char *path;

    if (check_break())
        return;
    if (!(path = AllocVec(PATHMAX, MEMF_ANY)))
        return;
    if (!(lock = Lock((STRPTR)dir, SHARED_LOCK))) {
        n_fail++;
        PrintFault(IoErr(), (STRPTR)dir);
        FreeVec(path);
        return;
    }
    /* Collect names first: rewriting .info files while ExNext walks the
       directory can make it skip or repeat entries. */
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(lock, fib)) {
            while (ExNext(lock, fib)) {
                const char *n = fib->fib_FileName;
                BOOL isdir = fib->fib_DirEntryType > 0 && fib->fib_DirEntryType != ST_SOFTLINK;
                LONG len = strlen(n);
                if (!isdir && !ends_info(n))
                    continue;
                if (isdir && !o_all)
                    continue;
                if ((e = AllocVec(sizeof(*e) + len, MEMF_ANY))) {
                    strcpy(e->name, n);
                    e->isdir = isdir;
                    if (!isdir)
                        e->name[len - 5] = 0;
                    e->next = NULL;
                    *tail = e;
                    tail = &e->next;
                }
            }
        }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(lock);

    for (e = list; e; e = e->next) {
        if (broken)
            break;
        strcpy(path, dir);
        if (!AddPart(path, e->name, PATHMAX))
            continue;
        if (e->isdir)
            scan_dir(path, NULL);
        else if (!pat || *e->name == 0 || MatchPatternNoCase((STRPTR)pat, e->name))
            process_icon(path);
    }
    while (list) {
        e = list->next;
        FreeVec(list);
        list = e;
    }
    FreeVec(path);
}

static void process_arg(const char *arg)
{
    char *base, *pat;
    LONG len = strlen(arg);
    LONG wild;

    base = AllocVec(PATHMAX, MEMF_CLEAR);
    pat = AllocVec(PATHMAX * 2 + 2, MEMF_CLEAR);
    if (!base || !pat)
        goto out;
    if (len >= PATHMAX) {
        PrintFault(ERROR_LINE_TOO_LONG, (STRPTR)arg);
        goto out;
    }
    strcpy(base, arg);
    if (ends_info(base))
        base[len - 5] = 0;

    wild = ParsePatternNoCase(FilePart(base), pat, PATHMAX * 2 + 2);
    if (wild == 1) {
        char *fp = PathPart(base);
        *fp = 0;
        scan_dir(base, pat);
    } else if (ends_info(arg)) {
        process_icon(base);
    } else {
        BPTR lock = Lock(base, SHARED_LOCK);
        struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
        BOOL isdir = FALSE;
        if (lock && fib && Examine(lock, fib))
            isdir = fib->fib_DirEntryType > 0;
        if (fib)
            FreeDosObject(DOS_FIB, fib);
        if (lock)
            UnLock(lock);
        if (isdir)
            scan_dir(base, NULL);
        else
            process_icon(base);
    }
out:
    if (base) FreeVec(base);
    if (pat) FreeVec(pat);
}

/* ------------------------------------------------------------------ */

/* Workbench start: the drawer of a shift-clicked icon, else the program's own. */
static int wb_main(struct WBStartup *wbs)
{
    char *path = AllocVec(PATHMAX, MEMF_CLEAR);
    int rc;

    if (!path)
        return RETURN_FAIL;
    if (wbs->sm_NumArgs > 1) {
        struct WBArg *a = &wbs->sm_ArgList[1];
        NameFromLock(a->wa_Lock, path, PATHMAX);
        if (a->wa_Name && *a->wa_Name)
            AddPart(path, a->wa_Name, PATHMAX);   /* a drawer icon: go into it */
    } else
        NameFromLock(wbs->sm_ArgList[0].wa_Lock, path, PATHMAX);
    rc = gui_main(path);
    FreeVec(path);
    return rc;
}

int main(int argc, char **argv)
{
    LONG args[A_COUNT] = { 0 };
    struct RDArgs *rda;
    STRPTR *files;
    int rc = RETURN_OK;

    if (!(IconBase = OpenLibrary("icon.library", 44))) {
        if (argc)
            PutStr("IconFix needs icon.library 44 or newer (AmigaOS 3.5+).\n");
        return RETURN_FAIL;
    }
    if (argc == 0) {
        rc = wb_main((struct WBStartup *)argv);
        CloseLibrary(IconBase);
        return rc;
    }
    if (!(rda = ReadArgs((STRPTR)TEMPLATE, args, NULL))) {
        PrintFault(IoErr(), (STRPTR)"IconFix");
        CloseLibrary(IconBase);
        return RETURN_FAIL;
    }
    o_all = args[A_ALL] != 0;
    o_dry = args[A_DRYRUN] != 0;
    o_undo = args[A_UNDO] != 0;
    o_force = args[A_FORCE] != 0;
    o_opaque = args[A_OPAQUE] != 0;
    o_quiet = args[A_QUIET] != 0;
    conv_newicons = args[A_NEWICONS] != 0;
    files = (STRPTR *)args[A_FILES];

    if (args[A_PALETTE] && !conv_load_palette((char *)args[A_PALETTE])) {
        Printf("%s: no colour map found (not an ILBM picture?)\n", args[A_PALETTE]);
        rc = RETURN_FAIL;
    } else if (args[A_GUI] || !files || !*files) {
        rc = gui_main(files && *files ? (char *)*files : "");
    } else {
        for (; *files && !broken; files++)
            process_arg(*files);
        Printf("%ld %s, %ld skipped, %ld failed.\n", n_conv,
               (LONG)(o_undo ? (o_dry ? "to restore" : "restored")
                             : (o_dry ? "to convert" : "converted")),
               n_skip, n_fail);
        if (broken)
            rc = RETURN_WARN;
        else if (n_fail)
            rc = RETURN_ERROR;
    }
    FreeArgs(rda);
    CloseLibrary(IconBase);
    (void)version;
    return rc;
}
