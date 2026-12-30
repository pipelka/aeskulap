# SPDX-License-Identifier: GPL-2.0-or-later

# Compile the GResource bundle (.ui files, icons) into the binary.
# The generated source auto-registers the resource at startup, so runtime
# code only needs the resource path strings (e.g.
# "/org/aeskulap/Aeskulap/ui/mainwindow.ui").
aeskulap_gresource = gnome.compile_resources(
  'aeskulap-gresource',
  'gresource.xml',
)

install_data('aeskulap.desktop',
  install_dir: get_option('datadir') / 'applications',
)

install_data('aeskulap.1',
  install_dir: get_option('mandir') / 'man1',
)

# Application icon for the desktop entry (the rewritten UI uses themed
# symbolic icons; only the app icon itself ships as a file).
install_data('../pixmaps/aeskulap.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
)
install_data('../pixmaps/aeskulap.png',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / '64x64' / 'apps',
)
