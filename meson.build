project('aeskulap', 'cpp',
  version: '0.3.0',
  license: 'GPL-2.0-or-later',
  default_options: [
    'cpp_std=c++20',
    'warning_level=2',
    'buildtype=debugoptimized',
  ],
)

i18n = import('i18n')
gnome = import('gnome')

# GUI toolkit availability. `-Dgtk4=false` forces the headless core build
# (config/imagepool modules + nogui stub) even when the toolkit is installed.
build_gtk = get_option('gtk4')
if build_gtk
  gtk4_dep = dependency('gtk4', version: '>= 4.0')
  gtkmm_dep = dependency('gtkmm-4.0', version: '>= 4.0')
else
  gtkmm_dep = declare_dependency()
endif
# System DCMTK (>= 3.6) via dcmtk.pc from libdcmtk-dev; replaces the vendored tree.
# gtkmm-4.0 pulls in glibmm-2.68 + giomm-2.68 (bundled in libglibmm-2.68-dev).
dcmtk_dep = dependency('dcmtk', version: '>= 3.6.7')

# sigc++ is used by the signal members of the non-GUI module headers
# (settings.hh, pool.hh, network.hh), so it must be available even in the
# headless -Dgtk4=false build where gtkmm is not linked.
sigcxx_dep = dependency('sigc++-3.0', version: '>= 2.10')

# All modules may include each other's headers by bare name
# (e.g. #include "pool.hh" from widgets/).
aeskulap_includes = include_directories('.', 'configuration', 'imagepool', 'widgets', 'src')

add_project_arguments('-DGETTEXT_PACKAGE="aeskulap"', language: 'cpp')

subdir('configuration')
subdir('imagepool')
if build_gtk
  subdir('widgets')
endif
subdir('data')
subdir('src')
subdir('tests')

# Translations: i18n.gettext() must be called from inside po/ so meson
# resolves LINGUAS/POTFILES.in relative to that directory (see po/README.md).
subdir('po')