# Preferences and settings

Open preferences with <kbd>Ctrl</kbd>+<kbd>P</kbd> or ☰ → *Preferences*.
The dialog has four pages:

1. **Local DICOM entity** — AE title, listening port, character encoding
   (see [Network](network.md)).
2. **Servers** — the PACS list (see [Network](network.md)).
3. **Presets** — window/level presets: a list (name, modality, description,
   center, width) with **Add** / **Remove**. The *Window/Level…* toolbar
   button applies presets to the active view.
4. **Interface** — the series-filmstrip thumbnail size: edge length of the
   square thumbnails in pixels (64–512, default 192); it applies
   immediately to an open filmstrip.

![Preferences dialog, Local DICOM page: AE title, listening port and character set](images/settings-local.png)

*Local DICOM page: the entity this application presents on the network.*

![Preferences dialog, Servers page: PACS list with name, hostname, port, AE title and group, plus per-server details](images/settings-servers.png)

*Servers page: the PACS list and the details of the selected entry.*

![Preferences dialog, Window/Level page: preset table with modality, description, center and width, plus preset details](images/settings-presets.png)

*Window/Level page: the preset table and the details of the selected preset.*

![Preferences dialog, Interface page: thumbnail size spin button for the series filmstrip](images/settings-interface.png)

*Interface page: the filmstrip thumbnail size, in pixels.*

## Where settings live

```
$XDG_CONFIG_HOME/aeskulap/settings.ini     # usually ~/.config/aeskulap/
```

A plain `Glib::KeyFile` INI — no GConf, no database. Example:

```ini
[local]
ae-title = AESKULAP
port = 6000
encoding = ISO_IR 100

[servers]
count = 1

[server 1]
title = My PACS
hostname = pacs.example.org
ae-title = PACS
port = 104
group = hospital
lossy = false
relational = false

[presets]
count = 1

[preset 1]
name = CT Abdomen
modality = CT
description = abdomen routine
center = 40
width = 350

[ui]
sidebar-collapsed = true
filmstrip-size = 192
```

- The file is written by the application when you save preferences; the
  loader tolerates missing or unparsable entries (they fall back to
  defaults).
- Hand-editing is supported but prefer the UI: a malformed file is ignored
  per-section, and `count` must match the numbered groups.
- There is **no automatic migration** from the old GConf backend.
- The `[ui]` group holds interface state: `sidebar-collapsed` (the left
  panel, rewritten whenever the panel button is pressed and not shown in the
  dialog) and `filmstrip-size` (the filmstrip thumbnail size, shown on the
  **Interface** page).

## First-run presets

On the first run (no settings file yet) six default CT presets are seeded in
memory: Abdomen C50/W250, Head C50/W150, Lung C-550/W2000, Mediastinum
C50/W450, Spine C40/W300, Vertebrae C530/W2300. They are persisted the first
time you save settings. Re-seeding never happens again once a file exists.