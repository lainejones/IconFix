# IconFix

Old 8-colour icons (MagicWB, MUI 3.8 and lots of 90s software) show up magenta
and cyan on an AmigaOS 3.2 Workbench, because they borrow screen pens 4–7 and
expect the MagicWB colours there. IconFix gives each such icon a palette-mapped
colour image with the MagicWB palette, the same kind of icon 3.2 ships with, so
Workbench shows it in the right colours whatever your screen palette is.

The original planar image is kept, so the icons still work on 1.3–3.1.

![before and after](docs/before-after.png)

Needs icon.library 44 or newer (OS 3.5, 3.9, 3.1.4, 3.2). The viewer also
needs the ReAction classes (3.2 or 3.1.4).

## Viewer

![viewer](docs/viewer.png)

Double-click IconFix, or run `IconFix` with no arguments (or `IconFix <drawer> GUI`).

- The list shows every icon in the drawer with its type, size and status:
  **Needs fix**, **Fixed** (colour image plus the full old image, so it can be
  undone), **OK, colour**, **OK, 4 cols**, **OK, NewIcons**, **Too big** (old icons over
  256x256, the largest a colour icon can be). Plain directories
  are listed too; double-click a drawer to go into it, **Parent** to go back,
  or pick one with the drawer gadget.
- **As it is** shows the selected icon (normal and selected image) the way
  Workbench draws it now; **After Fix** shows what it will look like.
- **Fix selected** / **Fix all** (asks first) / **Undo selected**. The list
  is multi-select. **Opaque background** keeps pen 0 solid. **Include
  NewIcons** makes Fix also turn NewIcons into 3.2 colour icons (the
  `IM1=`/`IM2=` tool types are dropped, the old image is kept).
- Shift-click a drawer together with IconFix on Workbench to open it there.
- **Edit...** (or double-click a tool or project icon) opens the editor.

## Editor

![editor](docs/editor-tools.png)

- Zoomed canvas: **Pencil** (drag to draw), **Line**, **Box**, **Filled**,
  **Circle**, **Filled circle** (press, drag, release; circles fill the dragged
  box, so drag a square for a round one; the status line shows the size), **Fill**, **Pick**
  (takes a colour, then back to Pencil), **Undo** (one step), **Clear**.
  The right mouse button draws with colour 0. The status line shows the pixel
  and colour under the mouse.
- **Flip H**, **Flip V**, and **< > ^ v** shift the image by one pixel
  (wrapping round); all can be undone.
- **Editing: Normal / Selected** switches image; an icon without a selected
  image gets one (a copy of the normal image). **Copy to other** copies the
  image being edited over the other one (undoable).
- Palette: click a swatch, change it with the R/G/B sliders, **Add colour**
  (up to 256). **Colour 0 transparent**.
- Icon: **Type** (Disk, Drawer, Tool, Project, Trashcan, Device, Kick,
  AppIcon; drawer-like types get default drawer window data, others lose it),
  default tool (tools and projects), stack (tools).
- **Tool types**: click a line to edit it in the line below (Return confirms),
  **New** adds a line, **Remove** deletes the selected one. NewIcons image
  lines are hidden and not written back.
- **Save brush...** writes the image being edited as an ILBM brush (icon
  palette, colour 0 as transparent colour) for DPaint/PPaint.
  **Load brush...** reads an ILBM brush (uncompressed or ByteRun1, mask or
  transparent colour, EHB) into the image being edited; its colours are
  matched to the icon palette, new ones added (up to 256). A brush of another
  size can resize the icon (it asks); the other image is then cropped or padded.
- **Save** writes a colour icon. With **Update old-style image** and at most
  8 colours used, the old planar image is rebuilt too, so the icon still
  looks right on 1.3–3.1. **Close** asks before throwing changes away.

## CLI

    IconFix FILES/M,ALL/S,DRYRUN=TEST/S,UNDO/S,FORCE/S,OPAQUE/S,NEWICONS/S,PALETTE/K,QUIET/S,GUI/S

| Argument | Meaning |
|---|---|
| FILES | Drawers (their icons are fixed), `name.info` files, or patterns (`MUI/#?`) |
| ALL | Go into subdrawers too |
| DRYRUN / TEST | Only list what would be done |
| UNDO | Remove the colour image again (only from icons with a matching planar image) |
| FORCE | Also convert 4-colour icons (useful with PALETTE) |
| OPAQUE | Keep pen 0 solid instead of transparent |
| NEWICONS | Also convert NewIcons to colour icons |
| PALETTE | Use the colour map of an ILBM picture instead of MagicWB |
| QUIET | Only print the summary |
| GUI | Open the viewer (on the first FILES drawer) |

Examples:

    IconFix SYS:MUI ALL DRYRUN
    IconFix SYS:MUI ALL
    IconFix Work:Games/#? ALL
    IconFix SYS:MUI ALL UNDO

Icons that are already colour icons (GlowIcons, the 3.2 set), NewIcons, and
4-colour icons are left alone.

Icon size: colour icons (the 3.5/3.2 format) are at most 256x256, because the
file stores width and height in one byte each. The editor works up to that
size; old-style icons bigger than that are shown but not converted.

## Building

    wsl -e bash -lc 'cd /mnt/c/projects/IconFix && ./build.sh'

## Planned

Testing on 3.1.4 and 3.9. Ideas are in `DESIGN.md`.

## Release

    wsl -e bash -lc 'cd /mnt/c/projects/IconFix && ./build.sh'
    python tools/mkpkg.py
    pwsh -File tools\pack.ps1

gives `out/release/IconFix.lha` (packed and checked with LhA on the Copperline
3.2.3 test system) and `out/release/IconFix.readme` for Aminet. Licence: GPL-3.0.
