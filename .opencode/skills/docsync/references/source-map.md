# Source map: doc claim → code

Every documented claim and where its truth lives. Paths are repo-relative.
The audit script (`scripts/audit.sh`) prints the raw ground truth for the
"Source" column; the doc side must be read, not grepped blindly.

| Doc location | Claim | Source of truth |
| --- | --- | --- |
| `README.md`, `docs/index.md`, `docs/manual/introduction.md` | version string ("0.3.0") | `meson.build` `project(... version:)`, `debian/changelog` |
| `docs/manual/viewing.md` mouse/keyboard table (Ctrl+O, Ctrl+P, F11, Ctrl+Q) | accelerators | `src/mainwindow.cc` `set_accels_for_action(...)` |
| `docs/manual/viewing.md` menu mentions, `docs/manual/images/menu-open.png` | menu items and sections | `src/mainwindow.cc` `init_menu()` (`section->append(gettext(...), action)`) |
| `docs/manual/viewing.md` toolbar table | toolbar buttons/tools | `data/ui/mainwindow.ui` (`button_*`, `tool_*` ids), handlers in `src/mainwindow.cc` |
| `docs/manual/viewing.md` tiling section (Automatic, 1×1 … 3×2) | layout menu entries | `src/mainwindow.cc` `layout_menu->append(...)` |
| `docs/manual/viewing.md` mouse behaviour (wheel zoom, mid/right pan, W/L drag axes, double-click, Shift+drag walk) | gestures | `widgets/display.cc` event handlers, `src/mainwindow.cc` accelerators |
| `docs/manual/viewing.md` status bar (`Image N`) | status text | status label updates in `src/mainwindow.cc` / `widgets/` |
| `docs/manual/viewing.md` region list (collapsible left panel, default collapsed, persisted) | panel toggle button + stored state | `data/ui/mainwindow.ui` `button_toggle_sidebar`, `src/mainwindow.cc` `on_toggle_sidebar()`, `configuration/settings.cc` `[ui] sidebar-collapsed` |
| `docs/manual/viewing.md` + `images/windowlevel-dialog.png` | Window/Level dialog: title, Close/Apply buttons, preset columns | `src/dialogs.cc` `WindowLevelDialog` (title `gettext("Window/Level Presets")`, `add_button` labels), `data/ui/windowleveldialog.ui` |
| `docs/manual/preferences.md` page list + `images/settings-*.png` | Preferences stack pages and titles | `src/dialogs.cc` `SettingsDialog` `set_page("page_*", …, gettext(...))`, `data/ui/settingsdialog.ui` |
| `docs/manual/preferences.md` INI example (`[local]`, `[server N]`, `[preset N]` and keys) | settings file format | `configuration/settings.cc` KeyFile group/key strings and defaults |
| `docs/manual/preferences.md` first-run preset seeding (six CT presets, C/W values) | seeded presets | `configuration/settings.cc` seeding code |
| `docs/manual/network.md` operations (C-ECHO/C-FIND/C-STORE/C-MOVE), empty-filter quirk, dcmqrscp notes | network behaviour | `imagepool/network.hh` methods, C-FIND tag construction in `imagepool/network.cc` / `imagepool/pool.cc` |
| `docs/manual/network.md` + `images/settings-servers.png` server fields (lossy, relational, group) | Server model | `configuration/settings.hh` `Server`, checkboxes in `data/ui/settingsdialog.ui` |
| `docs/manual/opening-images.md` (files, DICOMDIR, multiframe, study browser) | loaders | `imagepool/pool.cc` loaders; `samples/README.md` attribution |
| `docs/manual/installation.md`, README build section, `AGENTS.md` | build commands, dependencies | `meson.build`, `debian/control`, `debian/rules` |
| `docs/manual/introduction.md` + `troubleshooting.md` + README limitations | JPEG2000/CharLS, C-MOVE memory-only, GTK 4.8.3 Wayland popover regression | code comments in `imagepool/`, `docs/rewrite-plan.md` known limitations |
| `mkdocs.yml` nav | every `docs/**/*.md` reachable; no dead targets | `mkdocs.yml` vs `docs/` tree (audit script checks both directions) |
| every `*.md` in `docs/` + `README.md` | image links resolve | filesystem (audit script checks) |

## Comparison notes

- Accel strings in code use Gtk accel syntax (`<Ctrl>o`); docs use
  `<kbd>Ctrl</kbd>+<kbd>O</kbd>`. Compare case-insensitively on the key.
- Menu labels are `gettext()`-wrapped; the English literal in the source is
  what docs must quote. Ellipsis character: `…` (U+2026), not `...`.
- Dialog titles in docs must match `gettext("…")` exactly ("Preferences",
  "Window/Level Presets", "Add Window/Level Preset", "Please wait").
- Settings keys: docs show the INI spelling (`ae-title`); code uses the same
  strings as KeyFile keys - any rename in `configuration/settings.cc` is a
  doc-breaking change.