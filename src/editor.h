#ifndef ICONFIX_EDITOR_H
#define ICONFIX_EDITOR_H

#include <exec/types.h>
#include <intuition/screens.h>
#include <intuition/intuition.h>

/* Edit the icon of object `path` (no ".info") in a window on scr.
   parent (may be NULL) gets a busy pointer meanwhile.
   Returns TRUE if the icon was saved. */
BOOL editor_run(struct Screen *scr, const char *path, Object *parentwinobj);

#endif
