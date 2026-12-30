# Aeskulap

**Open-source DICOM medical image viewer and network client.**

[Homepage](https://aeskulap.nongnu.org/) · [Source](https://github.com/pipelka/aeskulap) ·
[Manual](https://pipelka.github.io/aeskulap/) ·
License: GPL-2.0-or-later

> **Note: this project is developed by an AI.**
> The current Aeskulap codebase — the 0.3.0 rewrite and everything after it
> — was written by an AI coding agent (an OpenCode agent running the
> `radiance/coding` model) under the direction of the project maintainer,
> who sets the plan, reviews the work and commits it. The original
> 2004–2007 implementation is human-made (see [AUTHORS](AUTHORS)). The
> software comes with no warranty (see [COPYING](COPYING)); review it
> critically before relying on it, in particular in medical contexts.

![Aeskulap viewing a chest CT series from the bundled sample data](docs/screenshot.png)

Aeskulap viewing six consecutive slices of a real chest CT from the bundled
sample data (patient `LIDC-IDRI-0001`, The Cancer Imaging Archive,
CC BY 3.0 — see [samples/README.md](samples/README.md)).

Aeskulap loads and renders DICOM (Digital Imaging and Communications in
Medicine) images, and acts as a DICOM network client: it queries, fetches
and stores studies against archive nodes (PACS) over the network. The goal
of the project is to be a full open-source replacement for commercially
available DICOM viewers.

Version 0.3.0 is a ground-up rewrite of the circa-2006 codebase onto a
modern stack: **C++20, gtkmm-4.0 / GTK 4, Meson, Gtk::Builder + GResource,
system DCMTK ≥ 3.6** (see [History](#history) and
[docs/rewrite-plan.md](docs/rewrite-plan.md)).

## Features

- **Local viewing**: single DICOM files and DICOMDIR directory structures;
  CT/MR and other modalities; uncompressed, RLE, JPEG (lossless and lossy)
  transfer syntaxes; multiframe images.
- **Rendering**: dcmimgle-based window/level with dataset-derived fallbacks,
  image inversion, per-view render caching.
- **Viewing tools**: window/level drag, value picker (pixel read-out at the
  cursor), 3D cursor synchronization across views, walk-through browsing
  (Shift+drag / Shift+wheel), zoom/pan, N×M tile layouts, series filmstrip.
- **Network (DICOM SCU)**: C-ECHO, C-FIND (study queries with filters),
  C-STORE (push local studies) and C-MOVE (fetch studies; local reception
  listener).
- **Settings**: servers, window/level presets, local DICOM entity — persisted
  in a plain INI file (no GConf, no database).
- **i18n**: gettext translations (de, en, es, hu, pt).
- **Tests**: headless unit/contract suite plus a synthetic DICOM test-data
  generator.
- **Sample data**: [`samples/`](samples/README.md) — six real, de-identified
  chest CT slices (LIDC-IDRI, CC BY 3.0) with a generated DICOMDIR, for
  demos and manual testing.

## Building

### Dependencies (Debian bookworm / trixie)

```sh
sudo apt install build-essential pkg-config meson ninja-build \
                 libgtkmm-4.0-dev libdcmtk-dev gettext \
                 libsndfile-dev libtiff-dev zlib1g-dev libssl-dev \
                 dcmtk
```

`libgtkmm-4.0-dev` pulls in glibmm-2.68 and giomm-2.68 (giomm ships inside
`libglibmm-2.68-dev`). The `dcmtk` package provides the command-line tools
(`storescp`, `findscu`, …) useful for testing; the library comes from
`libdcmtk-dev`. On other distributions install the equivalents: a C++20
compiler, meson, ninja, pkg-config, gtkmm-4.0, glibmm/giomm 2.68, DCMTK ≥ 3.6
and gettext.

### Compile

```sh
meson setup build
ninja -C build
meson test -C build        # optional: run the unit tests
sudo meson install -C build
```

Useful variants:

```sh
meson setup build-nogui -Dgtk4=false && ninja -C build-nogui
#   headless build: config/imagepool modules + console stub, no GUI toolkit
ninja -C build imagepool/libimagepool.a
#   single target
rm -rf build               # full clean (builds are out-of-tree)
```

### As a .deb package

```sh
dpkg-buildpackage -us -uc -b
sudo dpkg -i ../aeskulap_0.3.0-1_amd64.deb
```

See [INSTALL](INSTALL) for the full build documentation.

## Using

- **Open local data**: `aeskulap file.dcm …`, or ☰ menu → *Open DICOM
  File…* / *Open DICOMDIR…* (Ctrl+O). A path whose basename is `DICOMDIR`
  is loaded as a directory structure.
- **Study browser**: local studies and C-FIND results share one tree
  (study → series → image); click a row to open the study, jump to a series
  or show a single image.
- **Viewing**: drag with the window/level tool to adjust contrast; the
  value picker reads out pixel values; the 3D cursor syncs cursor position
  across tiled views; Shift+drag or Shift+wheel walks through a series;
  double-click a tile for single-view mode; the ⊞ button picks the tile
  layout.
- **Window/level presets**: the *Window/Level…* button opens the preset
  dialog. On first run six default CT presets (Abdomen, Head, Lung,
  Mediastinum, Spine, Vertebrae) are seeded.
- **Network**: configure servers under ☰ → *Preferences* (Ctrl+P) → *Servers*.
  *Test connection* runs C-ECHO, *Search* runs a C-FIND study query with the
  filters above it; the study tree's *Fetch*/*Store* buttons move a selected
  study from a server (C-MOVE) or push a local study to a server (C-STORE).
- **Keyboard**: Ctrl+O open file, Ctrl+P preferences, F11 fullscreen,
  Ctrl+Q quit.

## Configuration

Settings live in `$XDG_CONFIG_HOME/aeskulap/settings.ini` (default
`~/.config/aeskulap/settings.ini`), a plain `Glib::KeyFile` INI:

```ini
[local]
ae-title = AESKULAP        # local DICOM AE title
port = 6000                # local DICOM TCP port (C-MOVE reception)
encoding = ISO_IR 100      # DICOM Specific Character Set

[servers]
count = 1

[server 1]
title = My PACS
hostname = pacs.example.org
ae-title = PACS
port = 104
group = hospital
lossy = false              # offer lossy JPEG transfer syntaxes
relational = false

[presets]
count = 1

[preset 1]
name = CT Abdomen
modality = CT
description = abdomen routine
center = 40
width = 350
```

The file is written by the application (Preferences dialog); the loader is
tolerant of missing or unparsable entries. There is no automatic migration
from the old GConf backend (which is long gone from Debian).

## Testing

```sh
meson test -C build                       # headless unit/contract suite
python3 tests/generate_testdata.py testdata   # synthetic DICOM corpus
```

The suite covers settings persistence (including first-run preset seeding),
metadata extraction and dcmimgle rendering (window/level, inversion), and —
when the DCMTK tools are installed — C-ECHO/C-STORE against a spawned
`storescp`. `generate_testdata.py` (needs `python3-pydicom`, `numpy` and the
DCMTK CLI tools) writes uncompressed/RLE/JPEG series, a multiframe image and
a DICOMDIR plus a manifest. For manual checks with real patient-derived
data, open [`samples/DICOMDIR`](samples/README.md) (six chest CT slices,
CC BY 3.0). A manual parity checklist for everything automation cannot
cover lives in [docs/smoke-checklist.md](docs/smoke-checklist.md).

## Architecture

| Path | Contents |
| --- | --- |
| `configuration/` | `libconfiguration`: `Settings` (KeyFile INI), `Server`, `WindowLevelPreset` |
| `imagepool/` | `libimagepool`: `Study`/`Series`/`Instance` model, file + DICOMDIR loaders, `DcmSCU` network ops, codec init, dcmimgle rendering |
| `widgets/` | `libwidgets`: `Display` (DrawingArea + cairo), `Tiler`, `SeriesView` |
| `src/` | the `aeskulap` executable: `Gtk::Application`, main window, dialogs, GMenu/actions |
| `data/` | desktop file, icon, `data/ui/*.ui` (Gtk::Builder), `gresource.xml` |
| `tests/` | unit/contract suite + test-data generator |
| `po/` | translations |

The public module headers (`configuration/settings.hh`, `imagepool/pool.hh`,
`imagepool/network.hh`, `widgets/display.hh`) keep DCMTK and gtkmm types
behind PIMPL; `tests/testsuite.cc` is the executable contract for them.
Network callbacks fire from worker threads — UI code marshals via
`Glib::Dispatcher`. See [AGENTS.md](AGENTS.md) for contributor-facing
details and [docs/rewrite-plan.md](docs/rewrite-plan.md) for the plan the
0.3.0 rewrite followed.

## Known limitations

- **JPEG2000** transfer syntax is not supported: Debian's `libdcmtk-dev`
  ships no CharLS headers, so J2K can be neither decoded nor proposed.
- **C-MOVE reception is memory-only** (no disk spooling), as in the legacy
  viewer; very large studies cost RAM.
- **GTK 4.8.3 (Debian bookworm) + Wayland**: opening menus/popovers on the
  Wayland backend hits an upstream GTK regression (negative popover
  allocation + pixman error; affects any GTK4 app there). Workaround:
  `GDK_BACKEND=x11 aeskulap …` (XWayland). Dialogs are unaffected.
- `dcmqrscp` 3.6.7 (test PACS) has server-side quirks: crashes on
  `StudyDate="*"` matching keys and bare TCP probes; prefer default fork
  mode; it does not return instance/modality summary counts.

## History

0.3.0 — 2026: complete rewrite (this release). C++20 on gtkmm-4.0/GTK 4,
Meson + Ninja, Gtk::Builder `.ui` files as GResource, system DCMTK ≥ 3.6
(replacing a vendored DCMTK 3.5.4), KeyFile settings (replacing GConf),
GIO menus/actions, TreeView study browser, dcmimgle→cairo rendering, unit
tests
and a synthetic test-data generator. Developed with AI assistance (OpenCode
coding agent, model radiance/coding) under maintainer direction.

The legacy line (superseded):

- **0.2.2** (unreleased legacy): invert, double-click single-series mode,
  query speedups, rendering performance, more charsets, value picker.
- **0.2.1** (2006): about dialog, SeriesView scroll fixes, multiframe fixes,
  specific-charset support, lossy compression, walk-through browsing,
  autolayout, SCU conformance, window/level presets.
- **0.2.0** (2005): local loading with prescan/progress, network error
  dialog, preferences dialog, C-ECHO, server groups, date filters, 3D
  cursor, autotools/gettext cleanup.
- **0.1.1 / 0.1.0** (2005): bugfix release; initial release.

The original 2006 implementation is preserved in git history (branch
`master`).

## Credits & license

Copyright © 2005–2026 Alexander Pipelka and the Aeskulap authors
(see [AUTHORS](AUTHORS)). Legacy UI assets © 2005 Alexander Pipelka; see
[pixmaps/README](pixmaps/README). The 0.3.0 rewrite was implemented with AI
assistance by an OpenCode coding agent (provider radiance, model coding);
credited in AUTHORS, the About dialog and `debian/copyright`.

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Free
Software Foundation, either version 2 of the License, or (at your option)
any later version. There is NO warranty; not even for MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE. See the [COPYING](COPYING) file for
details.