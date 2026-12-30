# Opening images

## From the command line

```sh
aeskulap file1.dcm file2.dcm        # each file becomes its own study
aeskulap /path/to/DICOMDIR          # directory structure -> one study tree
```

A path whose file name is `DICOMDIR` (any case) is loaded as a directory
structure; anything else is loaded as a plain image file.

## From the UI

- **☰ menu → Open DICOM File…** (or <kbd>Ctrl</kbd>+<kbd>O</kbd>, or the
  folder icon in the toolbar) — pick one or more image files.
- **☰ menu → Open DICOMDIR…** — pick a `DICOMDIR` file.
- The toolbar also has dedicated buttons for both actions.

Loading runs in the background with a progress dialog for large directories;
the UI stays responsive.

## What can be loaded

| Input | Result |
| --- | --- |
| Single image file | One study → one series → one instance |
| Directory of image files | One study per file |
| `DICOMDIR` | The full patient/study/series hierarchy |
| Multiframe image | One instance with several frames |

Supported pixel encodings: uncompressed (explicit and implicit VR little
endian), RLE, JPEG baseline (lossless and lossy). JPEG 2000 transfer syntaxes
are **not** supported (see [Troubleshooting](troubleshooting.md)).

## The study browser

Loaded studies and query results share one tree (left panel, lower half):
**study → series → image**, expandable row by row, with icons (folder icons
for local studies, a remote-folder icon for query results). Columns:
**Patient**, **Birth date**, **Description**, **Modality**, **Date/time**,
**Station**, **Server**.

Clicking a row:

- a **study** shows its series in the **Series** combo at the top of the
  viewer and tiles the first series' instances;
- a **series** jumps the viewer to that series;
- a single **image** shows that image alone (the filmstrip follows the
  selection).

Query results only carry the study level — their series and images appear
after the study has been fetched (see [Network](network.md)).

- **Local studies** button (query panel): switch the tree back to the
  studies loaded locally instead of network query results.
- **Remove** button (below the study tree): drop the selected study from
  the pool.

## Practice data

The source tree ships `samples/` — six consecutive chest CT slices with a
generated `DICOMDIR` (patient `LIDC-IDRI-0001`, LIDC-IDRI collection,
The Cancer Imaging Archive, CC BY 3.0). Open `samples/DICOMDIR` to see a
real study with a filmstrip and walk-through:

```sh
aeskulap /path/to/source/samples/DICOMDIR
```

## Next

- [Viewing and tools](viewing.md) — everything you can do with an open
  study.
- [Network](network.md) — fetch studies from a PACS instead.