# Manual smoke / parity checklist

For a final manual pass over the gtkmm-4 rewrite (0.3.0). Automated
coverage lives in `meson test` (see `tests/testsuite.cc`); this checklist
covers what only a human (or a real PACS) can confirm.

## Prerequisites

```sh
python3 tests/generate_testdata.py /tmp/testdata   # synthetic corpus
# optional, for network items:
apt install dcmtk                                  # storescp/findscu/dcmqrscp
```

## Local viewing

- [ ] `aeskulap /tmp/testdata/ct/ct_001.dcm` — CT phantom renders;
      study list shows the study.
- [ ] Open a DICOMDIR (`DICOMDIR` basename routing) — studies expand into
      series; double-click a series shows the filmstrip.
- [ ] Window/level: left-drag changes contrast; presets dialog applies the
      seeded CT presets (Abdomen/Head/Lung/…); invert toggle works.
- [ ] Value picker: click reads out the pixel value under the cursor.
- [ ] 3D cursor: enabled, cursor position syncs across tiled displays.
- [ ] Walk-through: Shift+left-drag (and Shift+wheel) steps through the
      series; multiframe instance steps frames.
- [ ] Tools: zoom (wheel), pan, layout menu 1x1..4x4, double-click a tile
      toggles single-view.
- [ ] Sidebar collapse: a fresh profile starts with the panel collapsed;
      the headerbar panel button hides/shows it (the viewer takes the full
      width; the divider position is restored), and the state persists in
      `[ui] sidebar-collapsed` across restarts.
- [ ] Compressed corpus: RLE and JPEG (lossless + lossy) series from
      `generate_testdata.py` render correctly. JPEG2000 is NOT supported
      (Debian's libdcmtk-dev lacks CharLS headers) — known limitation.

## Settings

- [ ] First run (fresh `$XDG_CONFIG_HOME`): six CT presets are seeded;
      changing anything writes `$XDG_CONFIG_HOME/aeskulap/settings.ini`.
- [ ] Settings dialog: local AE title/port, server list (add/edit/remove),
      preset list — all persist across restarts.

## Network (against a local test peer)

Start a peer: `storescp -od /tmp/incoming 11112` (or `dcmqrscp` with a
config). In the app:

- [ ] C-ECHO succeeds against a live peer; a dead peer fails fast with an
      error dialog (no hang).
- [ ] C-FIND against `dcmqrscp` lists studies in the result view; filtering
      by patient name/id narrows the list.
- [ ] C-STORE pushes a local study; the file appears under `/tmp/incoming`.
- [ ] C-MOVE fetches a study from `dcmqrscp` into the viewer (instances are
      held in memory — same as the legacy viewer).

Known dcmqrscp 3.6.7 quirks (server-side, not the app): crashes on
`StudyDate="*"` matching keys and on bare TCP probes; use default fork
mode; it does not return NumberOfStudyRelatedInstances/ModalitiesInStudy.

## Known platform issues

- **GTK 4.8.3 Wayland menu regression (Debian bookworm)**: on GTK
  4.8.3+deb12u1, opening any menu/popover on the *Wayland* backend logs
  `gtk_widget_size_allocate(): ... GtkPopoverContent ... width 0 and
  height -12` + `pixman_region32_init_rect: Invalid rectangle passed`
  and the popover does not render. This is an upstream GTK regression
  (also hits gnome-control-center, easyeffects, gnome-text-editor; see
  the Arch Linux bug task 77755 and Crostini reports) — not an Aeskulap
  bug. The X11 backend is unaffected. Workaround on affected systems:
  `GDK_BACKEND=x11 aeskulap ...` (runs under XWayland). Dialogs (e.g.
  Preferences via Ctrl+P) are separate windows and are NOT affected.

## Packaging

- [ ] `dpkg-buildpackage -us -uc -b` builds; `lintian` exits 0.
- [ ] `sudo dpkg -i ../aeskulap_0.3.0-1_amd64.deb` — binary, desktop
      entry, icon, man page and translations install; `aeskulap <file>`
      runs from the package.