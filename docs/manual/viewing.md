# Viewing and tools

## The main window

![Aeskulap main window: query panel and study browser tree on the left, toolbar and tiled viewer on the right, series filmstrip below](../screenshot.png)

*The main window with a six-slice chest CT series loaded (the bundled
[sample data](opening-images.md)): the study browser tree (study → series →
image), tiled viewer and filmstrip.*

The window has four regions:

- **Query panel and study browser** (left): the network filters and buttons
  on top, the shared study tree (local + query results, study → series →
  image) below, and the **Fetch** / **Store** / **Remove** buttons acting on
  the selected tree row underneath. The whole panel
  collapses with the panel button next to the menu button in the title bar;
  the viewer then uses the full width, and the divider position is restored
  when the panel comes back. It starts collapsed, and the choice persists
  across launches (`sidebar-collapsed` in the `[ui]` group of the settings
  file).
- **Toolbar** (top right): file actions, viewer tools, layout menu, the
  series combo and the window/level presets.
- **Viewer** (right): the tiled display of the selected series.
- **Filmstrip and status bar** (bottom): one thumbnail per instance of the
  selected series; the status bar shows the active instance (`Image N`).

The toolbar tools (left to right):

| Button | Tool | Behaviour |
| --- | --- | --- |
| folder | Open DICOM file… | file chooser |
| folder-clock | Open DICOMDIR… | DICOMDIR chooser |
| arrows | **Navigate** | default tool; pan/zoom only |
| pen | **Window/level** | left-drag adjusts window/level |
| pipette | **Value pick** | click reads out the pixel value |
| crosshair | **3D cursor** | click/drag places the synchronized cursor |
| grid | **Tiler layout** | menu: Automatic, 1 × 1, 2 × 2, 3 × 3, 2 × 3, 3 × 2 |
| (label) | **Window/Level…** | preset dialog |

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

![The Window/Level preset dialog: preset list with modality, description, center and width, plus add and remove buttons](images/windowlevel-dialog.png)

*The preset dialog opened from the Window/Level… toolbar button: picking a
row and pressing **Apply** sets the window center/width of the displayed
series.*

## Tiling and the filmstrip

- The **layout menu** (grid button) picks the grid: Automatic fits the
  instance count to the window; 1 × 1 … 3 × 2 are fixed grids.
- The **filmstrip** under the viewer shows every instance of the selected
  series as a thumbnail; the current instance is highlighted. Shift+drag or
  Shift+wheel over a view walks the series and keeps the filmstrip in sync.
  The thumbnail size is configurable (Preferences → **Interface**, 64–512 px,
  default 192); an open filmstrip resizes live.

![The tiler layout menu: Automatic plus the fixed 1 × 1, 2 × 2, 3 × 3, 2 × 3 and 3 × 2 grids](images/layout-menu.png)

*The layout menu (grid button).*

![Single-view mode: double-clicking a tile shows one image at full size, filmstrip below](images/single-view.png)

*Single-view mode — double-click a tile to enter it, double-click again (or
pick 3 × 3 in the layout menu) to return to tiling.*

## Status bar

The status bar reports the active instance (`Image N`) and transient
messages (loading, network activity).