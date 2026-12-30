# AGENTS.md

Aeskulap — open-source DICOM viewer in C++. Being **rewritten** (branch `rewrite`)
from the circa-2006 autotools / gtkmm-2.4 / GConf / libglademm / vendored-DCMTK
stack onto a modern **gtkmm-4.0 + Meson + Gtk::Builder + system DCMTK 3.6.x**
stack. See `docs/rewrite-plan.md` for the full plan. Upstream:
https://github.com/pipelka/aeskulap.

## Build (current, Meson)

```sh
meson setup build          # configure (first time)
ninja -C build             # build
meson test -C build        # run the unit tests
ninja -C install           # (meson install -C build) install
```

Headless build (no GUI toolkit; config/imagepool modules + console stub only):

```sh
meson setup build-nogui -Dgtk4=false && ninja -C build-nogui
```

### Dependencies (Debian bookworm / trixie)

```sh
apt install build-essential pkg-config meson ninja-build \
            libgtkmm-4.0-dev libdcmtk-dev gettext \
            libsndfile-dev libtiff-dev zlib1g-dev libssl-dev \
            dcmtk
# optional, for tests/smoke:
apt install xvfb python3-pydicom
```

Notes:
- `gtkmm-4.0` pulls in `glibmm-2.68` and `giomm-2.68` (giomm ships inside
  `libglibmm-2.68-dev`), giving `Gio::Menu`/`Gio::ListStore`/`Gio::Settings`/
  `Gio::SimpleAction` in C++.
- System DCMTK comes from `libdcmtk-dev` via `dcmtk.pc` (3.6.7 bookworm /
  3.6.9 trixie). Its `Requires.private` drags in `libssl libcrypto sndfile
  libtiff-4 zlib`, so those `-dev` packages are needed at build time.
- The vendored `dcmtk/` tree and the whole autotools system are **gone**; do not
  reintroduce them.

## Layout (current)

- `meson.build` — top level; `project(aeskulap, cpp, cpp_std=c++20)`, imports
  `i18n` + `gnome`, resolves deps, `subdir()`s the modules.
- `configuration/` — `libconfiguration` (static): `Settings` (Glib::KeyFile INI at
  `$XDG_CONFIG_HOME/aeskulap/settings.ini`), `Server`, `WindowLevelPreset`.
- `imagepool/` — `libimagepool` (static): `Study`/`Series`/`Instance` model,
  file + DICOMDIR loaders, `DcmSCU` network ops, codec init, dcmimgle render.
- `widgets/` — `libwidgets` (static): `Display` (DrawingArea + cairo), `Tiler`,
  `SeriesView`.
- `src/` — the `aeskulap` executable: `Gtk::Application`, main window + dialogs,
  GMenu/actions. `main-nogui.cc` is the headless stub.
- `data/` — `aeskulap.desktop`, icons, `data/ui/*.ui`, `gresource.xml` (compiled
  into the binary via `gnome.compile_resources`).
- `tests/` — `testsuite` (meson `test`).
- `po/` — translations (de, en, es, hu, pt).

## Frozen interfaces (Phase 0)

The public headers are **frozen** for the parallel sub-agent rewrite; do not edit
them without going through the main session (requests/coordination):
`configuration/settings.hh`, `imagepool/pool.hh`, `imagepool/network.hh`,
`widgets/display.hh`. Implementations live in the matching `.cc` files and may
use DCMTK/gtkmm freely behind PIMPL.

## Legacy build (pre-rewrite; for reference only)

The old code is preserved in git history (branch `master` and the pre-rewrite
commit on `rewrite`). Old module sources may still sit in the tree as a porting
reference until Phase 4 removes them. Historical facts about the old build:

- Autotools (`configure.in`/`Makefile.am`, `autogen.sh`); DCMTK 3.5.4 vendored
  in-tree and built into a private libdir via rpath.
- gtkmm-2.4 + libglademm-2.4 + gconfmm-2.6 + GConf; UI in `src/aeskulap.glade`
  loaded at runtime, widgets bound by id (`get_widget`/`get_widget_derived`).
- `main.cpp` located the glade file under `$datadir` via binreloc, falling back
  to the CWD.
- Preferences in GConf (schema `src/aeskulap.schemas`), not plain files.
- No tests; `make check` was a no-op.

These are exactly the things the rewrite replaces (GConf → KeyFile, glade →
`.ui`/Builder, vendored DCMTK → system, autotools → Meson, binreloc →
GResource).