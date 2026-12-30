# Aeskulap

**Aeskulap** is a free, open-source DICOM medical image viewer and network
client: it loads and renders DICOM images (CT, MR and other modalities) and
talks to archive nodes (PACS) over the DICOM network — query, fetch and push
studies.

![Aeskulap viewing a chest CT series](screenshot.png)

*The viewer showing six consecutive slices of a real chest CT from the
bundled [sample data](https://github.com/pipelka/aeskulap/tree/master/samples)
(LIDC-IDRI, The Cancer Imaging Archive, CC BY 3.0).*

This manual documents **Aeskulap 0.3.0**, the modern rewrite of the
circa-2006 viewer onto gtkmm-4 / GTK 4, Meson and system DCMTK. If you only
want a quick start, the [README](https://github.com/pipelka/aeskulap) covers
build and basic usage; the chapters here go deeper.

## What is in this manual

| Chapter | Contents |
| --- | --- |
| [Introduction](manual/introduction.md) | What Aeskulap does, platform notes |
| [Installation](manual/installation.md) | Package, build from source, first run |
| [Opening images](manual/opening-images.md) | Files, DICOMDIRs, the study browser |
| [Viewing and tools](manual/viewing.md) | Tiling, window/level, cursor, walk-through |
| [Network](manual/network.md) | Servers, C-ECHO/C-FIND/C-STORE/C-MOVE |
| [Preferences and settings](manual/preferences.md) | The settings file, presets |
| [Troubleshooting and FAQ](manual/troubleshooting.md) | Known issues and workarounds |

## Quick start

```sh
# Debian / Ubuntu (bookworm or newer)
sudo apt install aeskulap            # or install the .deb from the releases
aeskulap /path/to/image.dcm          # or a DICOMDIR, or nothing (empty start)
```

No package yet? Build it:

```sh
sudo apt install build-essential pkg-config meson ninja-build \
                 libgtkmm-4.0-dev libdcmtk-dev gettext \
                 libsndfile-dev libtiff-dev zlib1g-dev libssl-dev dcmtk
meson setup build && ninja -C build && sudo meson install -C build
```

Then open the bundled samples (`samples/DICOMDIR` in the source tree) and
have a look around — see [Opening images](manual/opening-images.md).

## License

Aeskulap is free software under the GNU General Public License, version 2 or
later (see `COPYING` in the source tree). The current codebase was written by
an AI coding agent under the direction of the project maintainer; the
original 2004–2007 implementation is human-made. See the README for details.