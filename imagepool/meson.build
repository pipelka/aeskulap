# SPDX-License-Identifier: GPL-2.0-or-later

libimagepool = static_library('imagepool',
  files('pool.cc', 'network.cc'),
  dependencies: [gtkmm_dep, dcmtk_dep, sigcxx_dep],
  link_with: libconfiguration,
  include_directories: aeskulap_includes,
)
