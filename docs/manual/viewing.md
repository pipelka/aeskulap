# Viewing and tools

## The main window

```
+------------------------------------------------------------------+
| ☰  |                     Aeskulap                     | –  □  × |
+----+---------------------------------------------------+---------+
| Query panel          | [open][dir][nav][W/L][pick][3d] |layout   |
|  (filters, server,   |  Series: [1. CT — (6) ▾]  Window/Level…  |
|   C-ECHO / Search)   |  [fetch][store][remove]                    |
|----------------------|------------------------------------------|
| Studies              |                                          |
|  Patient | ID | Date | |              tiled viewer               |
|  ...     |    |      | |                                          |
|----------------------|------------------------------------------|
| status: Image N      |  filmstrip (series thumbnails)          |
+----------------------+------------------------------------------+
```

The toolbar tools (left to right):

| Button | Tool | Behaviour |
| --- | --- | --- |
| folder | Open DICOM file… | file chooser |
| folder-clock | Open DICOMDIR… | DICOMDIR chooser |
| arrows | **Navigate** | default tool; pan/zoom only |
| pen | **Window/level** | left-drag adjusts window/level |
| pipette | **Value pick** | click reads out the pixel value |
| crosshair | **3D cursor** | click/drag places the synchronized cursor |
| grid | **Tiler layout** | menu: Automatic, 1×1, 2×2, 3×3, 2×3, 3×2 |
| (label) | **Window/Level…** | preset dialog |
| down-arrow tray | **Fetch (C-MOVE)** | fetch selected query result |
| upload tray | **Store (C-STORE)** | push current study to server |
| cross-out | **Remove study** | drop selected study |

## Mouse and keyboard

| Input | Action |
| --- | --- |
| mouse wheel | zoom (any tool) |
| middle / right drag | pan (any tool) |
| left drag, Window/level tool | horizontal: center, vertical: width |
| left click, Value pick tool | read out pixel value at cursor |
| left click / drag, 3D cursor tool | move the 3D cursor |
| <kbd>Shift</kbd>+drag or <kbd>Shift</kbd>+wheel | walk through the series |
| double click | toggle single-view / tiled mode |
| horizontal scroll over filmstrip | pan the filmstrip |
| <kbd>Ctrl</kbd>+<kbd>O</kbd> / <kbd>Ctrl</kbd>+<kbd>P</kbd> | open file / preferences |
| <kbd>F11</kbd> / <kbd>Ctrl</kbd>+<kbd>Q</kbd> | fullscreen / quit |

## Window/level

- **Drag**: with the Window/level tool active, dragging horizontally changes
  the window **center**, vertically the window **width** (scaled to the
  image's stored intensity range).
- **Presets**: the *Window/Level…* button opens the preset dialog: a list of
  saved presets (name, modality, description, center, width) with add/remove.
  Selecting a preset applies it to the active view. On first run six default
  CT presets are seeded (Abdomen C50/W250, Head C50/W150, Lung C-550/W2000,
  Mediastinum C50/W450, Spine C40/W300, Vertebrae C530/W2300).
- **Automatic window/level**: when a dataset carries no window/level tags,
  the viewer derives sensible values from the pixel histogram; inversion of
  photographic images is handled automatically.

## Tiling and the filmstrip

- The **layout menu** (grid button) picks the grid: Automatic fits the
  instance count to the window; 1×1 … 3×2 are fixed grids.
- The **filmstrip** under the viewer shows every instance of the selected
  series as a thumbnail; the current instance is highlighted. Shift+drag or
  Shift+wheel over a view walks the series and keeps the filmstrip in sync.

## Status bar

The status bar reports the active instance (`Image N`) and transient
messages (loading, network activity).