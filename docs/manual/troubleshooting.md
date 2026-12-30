# Troubleshooting and FAQ

## Menus/popovers do not render (Wayland, Debian bookworm)

**Symptom**: clicking ☰ (or the layout ⊞ button) produces nothing visible;
the log shows lines like

```
Gtk-WARNING **: gtk_widget_size_allocate(): attempt to allocate
GtkPopoverContent ... with width 0 and height -12
*** BUG *** In pixman_region32_init_rect: Invalid rectangle passed
```

**Cause**: an upstream GTK regression in 4.8.3+deb12u1 on the *Wayland*
backend. It affects any GTK 4 application there (gnome-control-center,
easyeffects, …), not just Aeskulap; the X11 backend is unaffected.

**Fix**: start Aeskulap under XWayland:

```sh
GDK_BACKEND=x11 aeskulap …
```

Dialogs (Preferences, About, …) are separate windows and work on any
backend. Newer GTK releases (Debian trixie and later) do not have the bug.

## A second launch does nothing

Aeskulap is a single-instance `GApplication`: starting another copy forwards
its arguments to the running instance and exits silently. If a launch seems
to do nothing, an instance is already running — possibly hidden or on
another workspace. Find and quit it (or use its window) instead of
expecting a new one.

## JPEG 2000 images are not displayed

JPEG 2000 transfer syntaxes are unsupported: Debian's `libdcmtk-dev` ships
without the CharLS headers, so J2K can be neither decoded nor proposed
during negotiation. Studies stored as J2K will fail to load. Everything
else (uncompressed, RLE, JPEG baseline lossless/lossy) works.

## Fetched studies disappear / use a lot of RAM

C-MOVE reception is memory-only by design (parity with the legacy viewer):
fetched studies live in the process until removed or quit. For very large
studies this costs RAM; there is no disk spooling.

## The bundled test PACS misbehaves

`dcmqrscp` 3.6.7 (used in tests) has server-side quirks: it crashes on
`StudyDate="*"` matching keys and on bare TCP probes, and it does not return
instance/modality summary counts. Prefer its default fork mode and concrete
date filters.

## Settings look wrong after an upgrade

Settings are a plain INI at
`$XDG_CONFIG_HOME/aeskulap/settings.ini`. There is no migration from the
ancient GConf backend; if a file from a very old setup is present, delete it
and re-configure (the loader tolerates garbage by falling back to
defaults, but a clean file is cleaner).

## Where to get help

- Issues and feature requests:
  <https://github.com/pipelka/aeskulap/issues>
- Build/test details: the README and `INSTALL` in the source tree.
- Contributor-facing architecture notes: `AGENTS.md`.