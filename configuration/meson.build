# SPDX-License-Identifier: GPL-2.0-or-later

# Settings persistence uses Glib::KeyFile. glibmm ships inside
# libglibmm-2.68-dev and is normally pulled in by gtkmm_dep, but the headless
# -Dgtk4=false build replaces gtkmm_dep with an empty declare_dependency(),
# so list glibmm explicitly to keep that configuration linkable.
glibmm_dep = dependency('glibmm-2.68', version: '>= 2.68')

libconfiguration = static_library('configuration',
  files('settings.cc'),
  dependencies: [gtkmm_dep, sigcxx_dep, glibmm_dep],
  include_directories: aeskulap_includes,
)
