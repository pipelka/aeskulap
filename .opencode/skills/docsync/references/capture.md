# Recapturing screenshots

Headless captures run on Xvfb + openbox + xdotool + ImageMagick `import`,
with `GDK_BACKEND=x11` (the Wayland backend has no input injection here and
GTK 4.8.3 has popover regressions there).

## Bring-up

```sh
Xvfb :97 -screen 0 1280x1000x24 >/dev/null 2>&1 & sleep 1.5
openbox >/dev/null 2>&1 & sleep 1          # a real WM: cooperative closes
export DISPLAY=:97 GDK_BACKEND=x11
cd <repo> && ./build/src/aeskulap samples/DICOMDIR >/tmp/shots-run.log 2>&1 & sleep 4
APP=$!
```

## Finding and sizing windows

- Candidate windows: `xdotool search --pid $APP`; keep only mapped ones
  (`xwininfo -id $w` → `Map State: IsViewable`).
- Main window = the 1280-wide one. `xdotool windowsize $MAIN 1280 1000`.
- Dialogs appear as new mapped windows; snapshot the window list **before**
  the click that opens them and diff after:
  `NEW=$(comm -13 <(echo "$BEFORE" | sort) <(mapped | sort) | head -1)`.
- **Guard every `import -window "$id"` with `[ -n "$id" ]`** - an empty id
  makes `import` hang forever.

## Capturing

- Whole screen (menus/popovers open): `import -window root out.png`.
- Crisp dialog shots: `import -window "$DLG_ID" out.png`.
- Popovers (layout menu, ☰ menu): click the button, sleep ~1 s, shoot root,
  then `xdotool key Escape` to dismiss.
- Known offsets at 1280×1000 with the sample study loaded: layout-menu button
  (697, 79); Window/Level… button (1070, 79); hamburger (28, 27); first tile
  (550, 250) - double-click toggles single view. Settings tabs (dialog
  relative): y≈80, Local DICOM x≈165, Servers x≈415, Window/Level x≈685.

## Closing things down (do NOT skip)

- Close dialogs **cooperatively**: Alt+F4 (openbox sends WM_DELETE_WINDOW) or
  Escape. **Never `xdotool windowclose`**: it calls `XDestroyWindow` directly;
  GDK 4.8.3/X11 aborts on a foreign-destroyed live surface (assert in
  `_gdk_surface_destroy_hierarchy`, `egl_native_window`). That abort is a GTK
  quirk, not an app bug - see the commit `b3fc48b` message in git history.
- Clean up: `pkill -x aeskulap; pkill -x openbox; pkill -x Xvfb` (use `-x`;
  `pkill -f <pattern>` self-matches the invoking shell).

## Files and docs

- README shot: `docs/screenshot.png`. Manual shots:
  `docs/manual/images/<name>.png`.
- Every image in markdown gets descriptive alt text and an italic caption
  line; link from the chapter that explains the UI (see source-map.md).
- Rebuild the site after any doc change:
  `/tmp/opencode/mkdocsvenv/bin/mkdocs build --strict` (venv holds mkdocs
  1.6.1 + mkdocs-material; recreate with `python3 -m venv` + pip install if
  missing). `site/` is gitignored - never commit it.