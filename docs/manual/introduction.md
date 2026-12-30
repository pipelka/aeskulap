# Introduction

## What Aeskulap is

Aeskulap is a DICOM (Digital Imaging and Communications in Medicine) viewer
and network client. It can:

- **render DICOM images locally** — single files, DICOMDIR directory
  structures and multiframe images; uncompressed, RLE and JPEG (lossless and
  lossy) transfer syntaxes;
- **act as a DICOM SCU** — verify connectivity (C-ECHO), query archives for
  studies (C-FIND), push local studies to an archive (C-STORE) and fetch
  studies from an archive (C-MOVE, received on a local listener);
- **provide a full viewing toolkit** — window/level adjustment and presets,
  pixel value read-out, synchronized 3D cursors, walk-through browsing,
  zoom/pan, N×M tiling and a series filmstrip.

The project goal is to be a full open-source replacement for commercially
available DICOM viewers.

![The application menu: Open DICOM File, Open DICOMDIR, Fullscreen, Preferences, About Aeskulap and Quit](images/menu-open.png)

*The application menu (☰ button): file actions, fullscreen, preferences,
about and quit.*

## Version 0.3.0

0.3.0 is a ground-up rewrite of the circa-2006 codebase. The old stack
(autotools, gtkmm-2.4, libglademm, GConf, a vendored DCMTK 3.5.4) was
replaced by **C++20, gtkmm-4.0 / GTK 4, Meson, Gtk::Builder `.ui` files with
GResource, and system DCMTK ≥ 3.6**. Settings moved from GConf to a plain
INI file, menus from Glade XML to GIO menus/actions, and the project gained
unit tests and a synthetic test-data generator. The full plan lives in the
[rewrite plan](../rewrite-plan.md).

!!! note
    The rewrite was implemented by an AI coding agent (an OpenCode agent,
    model `radiance/coding`) under the direction of the maintainer, who set
    the plan, reviewed the work and committed it. The pre-2026 codebase is
    human-made. See the README for the full disclosure.

## Platform notes

- **Desktop environment**: Aeskulap is a GTK 4 application and follows the
  desktop's light/dark setting. It runs on X11 and on Wayland compositors
  (including remote/container sessions such as ChromeOS/Crostini).
- **Menus on Wayland with GTK 4.8.3**: on Debian bookworm's GTK
  4.8.3+deb12u1, opening menus or popovers on the *Wayland* backend is
  broken upstream (the popover does not render; the log shows negative-size
  allocation warnings). This affects any GTK 4 app there, not just Aeskulap.
  Workaround: start Aeskulap with `GDK_BACKEND=x11` (it then runs under
  XWayland). Dialogs are separate windows and are unaffected. See
  [Troubleshooting](troubleshooting.md).
- **Single instance**: Aeskulap is a `GApplication`, so it runs as a single
  instance. Starting a second copy hands its files to the running one and
  exits; it does *not* open a second window. If a launch appears to do
  nothing, look for an already-running (possibly hidden) instance.

## Where to go next

- [Installation](installation.md) — get it onto your system.
- [Opening images](opening-images.md) — load your first study.
- [Network](network.md) — connect to a PACS.