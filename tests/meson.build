# SPDX-License-Identifier: GPL-2.0-or-later

# GUI test suite requires the toolkit; guarded in the top-level meson.build.
if build_gtk
  testsuite = executable('testsuite',
    'testsuite.cc',
    dependencies: [gtkmm_dep],
    link_with: [libwidgets, libimagepool, libconfiguration],
    include_directories: aeskulap_includes,
  )
  test('unit', testsuite)
endif