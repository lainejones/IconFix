# IconFix â€” design

Goal: make old 8-colour icons (MagicWB, MUI 3.8, most 90s software) show the
right colours on an AmigaOS 3.2.x Workbench, and give 3.2 a proper icon
editor/viewer.

## The problem

MagicWB-style icons are **planar** images (3 bitplanes, pens 0â€“7) with no palette
of their own. They rely on the Workbench screen having the MagicWB colours in
pens 4â€“7. A stock 3.2 Workbench has other colours there, so greys come out
magenta/cyan. The stock 3.2 icons do not suffer because they are OS 3.5-style
**palette-mapped** ("colour") icons â€” an IFF `FORM ICON` (`FACE` + `IMAG`
chunks, each `IMAG` carrying its own palette) appended to the `.info`, which
icon.library remaps to the screen.

Verified with `tools/infodump.py` on `Clean 030 323`:
`MUI/Docs.info` = DRAWER 57x21 d3 pens 0â€“7, no FORM ICON;
`Prefs.info` = 8x8 d1 dummy planar + FORM ICON with paletted IMAGs.

## The fix

Add a palette-mapped image to the icon, built from the planar image pixel for
pixel, with the MagicWB palette (or a palette loaded from an ILBM). The planar
image is kept, so the icon still works on 1.3â€“3.1. All done through
icon.library v44+ (`GetIconTagList`, `IconControl`, `PutIconTagList`) â€” no
hand-written IFF.

MagicWB palette (pens 0â€“7):
`959595 000000 FFFFFF 3B67A2 7B7B7B AFAFAF AA907C FFA997`

Pen 0 is made transparent by default (so icons sit cleanly on a backdrop);
`OPAQUE` keeps it solid.

## Pieces

1. **IconFix** (CLI) â€” batch converter. *Milestone 1.*
   `IconFix FILES/M,ALL/S,DRYRUN/S,UNDO/S,OPAQUE/S,PALETTE/K,QUIET/S`
   - Converts only icons that are planar, depth >= 3, use a pen >= 4, and are
     not already palette-mapped or NewIcons.
   - `UNDO` drops the colour image again (only where the planar image is the
     same size as the colour image, i.e. one we could have made).
   - Needs icon.library 44+ (3.5, 3.9, 3.1.4, 3.2).
2. **IconFix GUI / editor** (ReAction, 3.2 native, OS 3.2 classes only).
   - Viewer — *done in 0.2 (2026-11-25)*, same executable (dual mode): browse a drawer, show each icon as planar and as colour, with type,
     format (planar / colour / NewIcons / dual), size, palette, tooltypes.
     "Fix" button runs the converter on the selection with a before/after view.
   - Editor (*milestone 3, first part in 0.3*: pencil/fill/pick/undo, normal +
     selected image, palette swatches + RGB sliders + add colour, transparency,
     default tool, stack, planar rebuild for <= 8 colours). 0.4 adds tool types and ILBM brush load/save; 0.5 line, box, filled box, flip, shift, clear; 0.6 copy to other image, icon type, NewIcons conversion (CLI NEWICONS, viewer checkbox). Still to do: pixel editor for normal + selected images (chunky, up to 256
     colours), palette editor, tools (pencil, line, rect, fill, pick, mirror,
     shift), convert planar <-> colour, NewIcons -> colour, transparency,
     frameless flag, default tool / tooltypes / stack / type editing, save as
     planar-only, colour-only or dual.
   - Import/export ILBM brushes (iffparse) so icons can be drawn in DPaint/PPaint.

## Testing

- Host: `tools/infodump.py` checks the written `.info` structure.
- Copperline (A1200 / KS 3.2.3 Workbench) for the real look and GUI clicks.

## Implementation notes

- gui.c must not use its own varargs `NewObject()` wrapper: one built with
  `&tag1` crashed layout.gadget (it walked a shifted tag list, #80000004).
  It uses amiga.lib's `NewObject` after `#undef NewObject` (the inline macro
  cannot be used with the ReAction `End` macros).
- The GUI runs on its own 32 KB stack (StackSwap) when started with less.
- `out/IconFix.dbg` logs GUI stages to `Test:dbg.txt` for Copperline runs.
- Saving a rebuilt planar image needs `ICONPUTA_PreserveOldIconImages, FALSE`,
  else icon.library writes back the planar image it loaded.
- libnix `sprintf` mangles `%02X`; editor.c formats hex itself (`hexcol`).
- Editor mouse input: canvas and swatches are `GA_ReadOnly` space gadgets; the
  window has `WA_ReportMouse`, `WA_RMBTrap` and MOUSEBUTTONS/MOUSEMOVE IDCMP,
  and `ew->MouseX/Y` are hit-tested against the geometry of the last render.
