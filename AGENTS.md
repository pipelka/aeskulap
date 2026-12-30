# AGENTS.md

Aeskulap — open-source DICOM viewer in C++. **The current codebase was
written by an AI coding agent** (OpenCode, model `radiance/coding`) under
the direction of the maintainer; the circa-2006
autotools / gtkmm-2.4 / GConf / libglademm / vendored-DCMTK codebase has
been **rewritten** (branch `rewrite`) onto a modern **gtkmm-4.0 + Meson +
Gtk::Builder + system DCMTK 3.6.x** stack. The rewrite is functionally
complete: all modules are implemented and the full app builds, launches,
loads real DICOM files and renders. See `docs/rewrite-plan.md` for the
plan that drove it. Upstream: https://github.com/pipelka/aeskulap.

## Workflow rules

- **Never push automatically.** Commit work locally and stop; run `git push`
  only when the maintainer explicitly asks for it in the current
  conversation. This applies to every branch and tag.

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
- `tests/` — `testsuite` (meson `test`, interface-contract tests that run in
  both GUI and headless builds) + `generate_testdata.py` (synthetic DICOM
  corpus: uncompressed/RLE/JPEG series, multiframe, DICOMDIR).
- `po/` — translations (de, en, es, hu, pt); `po/meson.build` holds the
  `i18n.gettext()` call so LINGUAS/POTFILES resolve.

## Module interfaces

The public headers are the module APIs and are what other modules link
against; DCMTK/gtkmm types stay hidden behind PIMPL in the `.cc`
implementations:

- `configuration/settings.hh` — `Settings` (singleton, KeyFile persistence),
  `Server`, `WindowLevelPreset`.
- `imagepool/pool.hh` — `Pool`/`Study`/`Series`/`Instance` model + loaders +
  dcmimgle rendering. `imagepool/network.hh` — `Network` (echo/find/store/
  fetch on worker threads; callbacks fire from worker threads, UI must marshal
  via `Glib::Dispatcher`). `imagepool/dicom-internal.hh` is a private bridge
  between pool.cc and network.cc — not a public API.
- `widgets/display.hh` — `Display` (DrawingArea + cairo), `Tiler`,
  `SeriesView`.

`tests/testsuite.cc` is the executable contract for these headers; keep it
green when touching them.

Known limitations (by design, see docs/rewrite-plan.md): JPEG2000 transfer
syntax unsupported (Debian's libdcmtk-dev lacks CharLS headers), C-MOVE
reception is memory-only.

## Legacy build (pre-rewrite; for reference only)

The old code was removed in Phase 4; it is preserved in git history (branch
`master` and the pre-rewrite commit on `rewrite`). Historical facts about
the old build:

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