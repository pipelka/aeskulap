# SPDX-License-Identifier: GPL-2.0-or-later

# Pure DICOM core: no toolkit symbols, so no gtkmm dependency (this module
# must also build in the headless -Dgtk4=false configuration).
libimagepool = static_library('imagepool',
  files('pool.cc', 'network.cc'),
  dependencies: [dcmtk_dep, sigcxx_dep],
  link_with: libconfiguration,
  include_directories: aeskulap_includes,
)
