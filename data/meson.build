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

# Application icon for the desktop entry (full icon set is the
# config/data agent's job; pixmaps/ still holds the legacy icons).
install_data('../pixmaps/aeskulap.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
)
install_data('../pixmaps/aeskulap.png',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / '48x48' / 'apps',
)
