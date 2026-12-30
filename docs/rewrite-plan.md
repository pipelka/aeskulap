# Aeskulap Rewrite — Implementation Plan

**Goal:** Replace the 2006 autotools / gtkmm-2.4 / GConf / libglademm / vendored-DCMTK
codebase with a modern C++20 rewrite on **gtkmm-4.0 + Meson + Gtk::Builder +
system DCMTK 3.6.x**, runnable on Debian bookworm (dev machine) and trixie.
Max 4 sub-agents.

---

## 1. Verified platform facts (checked against real packages)

| Item | Fact |
|---|---|
| bookworm | `libgtkmm-4.0-dev` 4.8.0-3, GTK 4.8.3, `libdcmtk-dev` 3.6.7, meson 1.0.1, ninja 1.11.1, gettext 0.21 |
| trixie | `libgtkmm-4.0-dev` 4.18.0-1, `libdcmtk-dev` 3.6.9 |
| **giomm** | Not a separate package — **bundled in `libglibmm-2.68-dev`** (285 headers: `Gio::Menu`, `Gio::ListStore`, `Gio::Settings`, `Gio::SimpleAction`, `Gio::ActionMap`, `Gio::Application`…). `gtkmm-4.0.pc` requires it, so `pkg-config gtkmm-4.0` works out of the box |
| TreeView | GTK4 kept `GtkTreeView`/`GtkListStore`/`GtkTreeStore` (verified in `libgtk-4-dev`; wrapped by gtkmm-4.0) — fallback if ColumnView friction appears |
| DCMTK 3.6 | `dcmtk.pc` ships in `libdcmtk-dev`. High-level `DcmSCU` available; low-level `ASC_*`/`DIMSE_*` also survived. Delta vs 3.5.4: `CONDITION`→`OFCondition`, `DIMSE_NORMAL`→`EC_Normal`, `ASC_ASSOCIATIONREJECTED`→`DUL_ASSOCIATIONREJECTED`, `DIMSE_PEER{REQUESTEDRELEASE,ABORTEDASSOCIATION}`→`DUL_*`, `EXS_JPEGProcess*TransferSyntax`→`EXS_JPEGProcess*`, `dcdebug.h` gone. Lossy-JPEG (IJG), lossless, RLE, JPEG-LS, JPEG2000 (CharLS), dcmtls all present in 3.6.7 **and** 3.6.9 |
| i18n | `xgettext --language=Glade` extracts old `.glade` but **not** Builder `.ui` (gettext 0.21) — `.ui` strings marked translatable now, extraction deferred |
| Test tooling | `storescp`, `findscu`, `storescu`, `movescu`, `dcmqrscp`, `dcmdump`, `dcmcjpeg`, `dcmdrle`, `dcmgpdir` installed; `python3-pydicom` 2.3.1 packaged |

Extracted reference headers left in `/tmp/opencode/{dcmtk,gtkmm4,gtk4}-inspect/`.

## 2. Debian packages

```sh
apt install build-essential pkg-config meson ninja-build \
            libgtkmm-4.0-dev libdcmtk-dev gettext \
            libsndfile-dev libtiff-dev zlib1g-dev libssl-dev \
            dcmtk
# optional (test/smoke):
apt install xvfb python3-pydicom
```

> Note: `libdcmtk-dev`'s `dcmtk.pc` has `Requires.private: libssl libcrypto
> sndfile libtiff-4 zlib`, so the four `-dev` libs above are needed at build
> time even though the app only links DCMTK.

**No longer needed / deleted:** `libgtkmm-2.4-dev`, `libglademm-2.4-dev`,
`libgconfmm-2.6-dev` (gone from Debian), `libgconf2-dev`, `gconf2`, `intltool`,
`autoconf/automake/libtool`, vendored `dcmtk/` (26 MB) + `patches/`,
`autopackage/`, `packaging/`, `aeskulap.cbp/.workspace`, `.cproject/.project/.cdtproject`,
`configure.mingw32`, `README.mingw32`, `autogen.sh`, `configure.in`, `Makefile.am`,
`acinclude.m4`, `ltmain.sh`, `gettext.h`, `ABOUT-NLS`, `COPYING.DCMTK`, binreloc.

## 3. Target architecture

Keep the four module directories (continuity, easy sub-agent ownership):

```
meson.build               # top-level: project(aeskulap, cpp, c++20), subdirs, i18n
configuration/            # libconfiguration: KeyFile Settings (XDG), Server, WindowLevelPreset
imagepool/                # libimagepool: Study/Series/Instance model, file + DICOMDIR loaders,
                          #   prescan, DcmSCU network (echo/find/store/move), codecs, dcmimgle render
widgets/                  # libwidgets: Display (DrawingArea+cairo), Tiler, SeriesView, tools
src/                      # aeskulap exe: Gtk::Application, MainWindow + .ui, dialogs, GMenu/actions
data/                     # aeskulap.desktop, icons, *.ui, gresource.xml
po/                       # keep de/en/es/hu/pt; fresh POT from rewrite
tests/                    # unit tests (meson test) + pydicom test-data generator
debian/                   # updated: dh + meson buildsystem
```

**Key design decisions**

- **Gtk::Application + GResource**: `.ui`/icons compiled into the binary
  (`gnome.compile_resources`), loaded via `Gtk::Builder::create_from_resource`
  — eliminates binreloc, `$datadir` hunting, CWD fallback.
- **UI**: hand-written `.ui` (Builder format); `ColumnView` + `Gio::ListStore`
  for study/server lists (fallback `TreeView`), `PopoverMenuBar` + `Gio::Menu`/
  `Gio::SimpleAction`, `Gtk::Dialog`/`AboutDialog`, `DrawingArea` + cairo.
- **Rendering**: DCMTK `dcmimgle` decodes + applies VOI LUT to an 8-bit plane →
  cairo image surface (cached, repaint on damage). Uncompressed, RLE, JPEG
  lossless/lossy, JPEG-LS, JPEG2000.
- **Network**: rewrite on **`DcmSCU`** (C-STORE/C-FIND/C-MOVE/C-ECHO with dataset
  callbacks) instead of ~1,500 lines of hand-rolled `ASC_*`/`DIMSE_*`; thin
  `Network` facade so the verified low-level API remains a fallback. TLS via dcmtls.
- **Settings**: `Glib::KeyFile` INI at `$XDG_CONFIG_HOME/aeskulap/settings.ini`.
  No schemas, no GConf, no intltool.
- **Loading**: worker threads + `Glib::Dispatcher` for progress/prescan.
- **i18n**: meson `i18n.gettext()` for C++; `.desktop` via `xgettext
  --language=Desktop`; `.ui` strings marked `translatable="yes"` now.
- **Baseline**: target the bookworm API level (gtkmm 4.8 / GTK 4.8) so one
  codebase builds on bookworm and trixie; avoid 4.10+-only APIs.

**Feature-parity checklist** (README 0.2.2 + code survey): local file open with
autolayout + prescan progress; DICOMDIR; C-ECHO test; C-FIND with filters
(patient name/ID, accession, modality, study description, date range); C-STORE
push; C-MOVE fetch; server groups; AE title/port/charset config; lossy-compression
transfer option; window/level with per-modality presets + invert; multiframe
nav/loop; 3D cursor slice sync; value picker; walk-through (shift+drag); N×N
tiler; single-series double-click mode; translations de/es/hu/pt.

## 4. Phases and sub-agent plan (max 4)

**Phase 0 — Skeleton & freeze (main session)** ✅ DONE
1. `apt install` the package set; branch `rewrite`.
2. `git rm` old build scaffolding, vendored `dcmtk/`, dead project files.
3. Write `meson.build` (top + per-module), gresource scaffold, `.gitignore`, and
   **freeze all public headers** (interfaces + model types only): `pool.hh`,
   `network.hh`, `display.hh`, `settings.hh`.
4. Gate: `meson setup build && ninja` green with stubs; headless `-Dgtk4=false`
   build green; `meson test` green; GUI smoke-runs under Xvfb. Commit.

**Phase 1 — Parallel module rewrites (4 sub-agents)**

Strict rules: each agent owns exactly one directory set, builds in its own
builddir (`build-a/`, `build-b/`, …), commits incrementally, never edits frozen
headers or other modules' files (requests go through the main session).

| Agent | Scope | Deliverables |
|---|---|---|
| **A — dicom-core** | `imagepool/` | tag helpers; file loader + prescan; DICOMDIR; `DcmSCU` network (echo/find/store/move) + server model; codec init; dcmimgle render → 8-bit planes |
| **B — view-widgets** | `widgets/` | `Display` (DrawingArea/cairo, W/L/invert/zoom/pan); `Tiler`; `SeriesView` + walk-through; value picker; 3D cursor |
| **C — config+data+i18n** | `configuration/`, `data/`, `po/` | KeyFile `Settings` + `ServerStore` + presets; `.desktop`, icons, gresource data; POT refresh |
| **D — app-shell** | `src/` | `Gtk::Application`; `MainWindow` + `.ui`; ColumnView study list + filters; settings/W-L/about/progress dialogs; GMenu + actions; wire A+B+C |

**Phase 2 — Integration (main + agents via follow-up):** full `ninja`, resolve
interface mismatches, end-to-end flows (open file → render; query → fetch →
render), fix-up commits.

**Phase 3 — Verification (main):**
- `meson test`: settings round-trip, tag extraction, transfer-syntax selection,
  server-store persistence (headless).
- Test data: `tests/generate_testdata.py` (pydicom) → synthetic CT/MR series in
  uncompressed + RLE (`dcmdrle`) + JPEG-lossless (`dcmcjpeg`); DICOMDIR via `dcmgpdir`.
- Smoke: install + manual parity checklist.
- Network: local `storescp`/`dcmqrscp` → C-ECHO/C-STORE/C-FIND/C-MOVE against the
  app; verify lossy-JPEG decode.
- Optional: `dpkg-buildpackage -us -uc`.

**Phase 4 — Cleanup & docs:** rewrite `README`/`INSTALL`, **update `AGENTS.md`**
(build becomes `meson setup build && ninja -C build`), final `debian/` update,
remove leftovers, tag/release decision.

**Estimated total: ~2–3 weeks.**

## 5. Risks & mitigations

1. **giomm is young/revived** (2.68, sparse docs) → Phase 0 spike; headers local;
   worst case raw C G* API for menus/stores.
2. **ColumnView boilerplate** → verified `TreeView`/`ListStore` fallback.
3. **DrawingArea/cairo performance** on large series → dcmimgle 8-bit pre-render,
   cached surfaces, damage-driven repaints.
4. **`DcmSCU` find/move callback quirks** → low-level `ASC_*`/`DIMSE_*` fallback.
5. **`.ui` translation extraction gap** → strings marked now; custom extractor or
   newer gettext later; code+desktop translations ship first.
6. **bookworm (gtkmm 4.8) vs trixie (4.18) drift** → code to the 4.8 baseline.
7. **Sub-agent drift/conflicts** → frozen headers, single-directory ownership,
   per-agent builddirs, phase gates, frequent commits on `rewrite`.

## 6. gtkmm-4.0 API notes discovered during Phase 0

- `Gtk::Container` is gone; `Gtk::Grid`/`Box` derive straight from `Gtk::Widget`.
  Iterate children with `get_first_child()`/`get_next_sibling()`; detach with
  `Widget::unparent()` (there is no `get_children()`/`remove_child()`).
- `Gtk::ApplicationWindow` has no static `create(app)`; construct with
  `ApplicationWindow(const Glib::RefPtr<Application>&)` and hold a `Glib::RefPtr`.
- `GResourceTarget` from `gnome.compile_resources()` goes in an executable's
  `sources:`, **not** `dependencies:`.
- Static-library `dependencies:` do not always propagate include dirs to
  consumers; the headless exe lists `sigcxx_dep`/`dcmtk_dep` explicitly.