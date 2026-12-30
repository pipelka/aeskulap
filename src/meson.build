# SPDX-License-Identifier: GPL-2.0-or-later

aeskulap_sources = files('main.cc', 'mainwindow.cc', 'dialogs.cc')

if build_gtk
  aeskulap_exe = executable('aeskulap',
    aeskulap_sources + [aeskulap_gresource],
    dependencies: [gtkmm_dep],
    link_with: [libwidgets, libimagepool, libconfiguration],
    include_directories: aeskulap_includes,
    install: true,
  )
else
  # No GUI toolkit: build the non-GUI modules and a headless console
  # stub so the C++ toolchain stays verifiable.
  aeskulap_sources = files('main-nogui.cc')
  aeskulap_exe = executable('aeskulap-nogui',
    aeskulap_sources,
    dependencies: [sigcxx_dep, dcmtk_dep],
    link_with: [libimagepool, libconfiguration],
    include_directories: aeskulap_includes,
    install: false,
  )
endif