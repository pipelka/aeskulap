# Installation

## Debian and Ubuntu

Build the package from the source tree (needs the build dependencies below):

```sh
dpkg-buildpackage -us -uc -b
sudo dpkg -i ../aeskulap_0.3.0-1_amd64.deb
```

The package installs the binary, the desktop entry, icons, translations and
man page, and passes `lintian` cleanly.

## Build from source

### Dependencies (Debian bookworm / trixie)

```sh
sudo apt install build-essential pkg-config meson ninja-build \
                 libgtkmm-4.0-dev libdcmtk-dev gettext \
                 libsndfile-dev libtiff-dev zlib1g-dev libssl-dev \
                 dcmtk
```

Notes:

- `libgtkmm-4.0-dev` pulls in glibmm-2.68 and giomm-2.68 (giomm ships inside
  `libglibmm-2.68-dev`).
- The DCMTK library comes from `libdcmtk-dev` (`dcmtk.pc`); its private
  requires (`libssl`, `libcrypto`, `libsndfile`, `libtiff-4`, `zlib`) need
  the corresponding `-dev` packages. The `dcmtk` package itself provides the
  command-line tools (`storescp`, `findscu`, …) useful for testing.
- On other distributions install the equivalents: a C++20 compiler, meson,
  ninja, pkg-config, gtkmm-4.0, glibmm/giomm 2.68, DCMTK ≥ 3.6, gettext.

### Compile

```sh
meson setup build
ninja -C build
sudo meson install -C build
```

Useful variants:

```sh
meson setup build-nogui -Dgtk4=false && ninja -C build-nogui
#   headless build: configuration + imagepool modules and a console stub,
#   no GUI toolkit needed
meson test -C build          # run the unit/contract suite
```

## Running

```sh
aeskulap                      # empty start
aeskulap image.dcm            # one or more DICOM files
aeskulap /path/to/DICOMDIR    # a DICOM directory structure
```

On the system with a broken Wayland menu stack (GTK 4.8.3, e.g. Debian
bookworm): `GDK_BACKEND=x11 aeskulap …`.

## First run

- Settings live in `$XDG_CONFIG_HOME/aeskulap/settings.ini`
  (default `~/.config/aeskulap/settings.ini`). The file is created when you
  save settings; nothing is required for a first run.
- On first run six default CT window/level presets are seeded
  (Abdomen, Head, Lung, Mediastinum, Spine, Vertebrae) — see
  [Preferences](preferences.md).
- A good way to learn the UI with real data: open `samples/DICOMDIR` from
  the source tree (six chest CT slices, LIDC-IDRI, CC BY 3.0).