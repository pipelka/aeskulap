# SPDX-License-Identifier: GPL-2.0-or-later
#
# Unit tests. Deliberately GUI-free: the testsuite exercises the frozen
# non-GUI interfaces (Settings, Pool, Network) so it builds and runs in both
# the normal and the headless (-Dgtk4=false) configuration, and one module's
# breakage does not block another module's test run.
#
# Owned by the main session during the rewrite; sub-agents must keep
# `meson test` green (it encodes the frozen-interface contract).

testsuite = executable('testsuite',
  'testsuite.cc',
  dependencies: [sigcxx_dep, dcmtk_dep],
  link_with: [libimagepool, libconfiguration],
  include_directories: aeskulap_includes,
)
test('unit', testsuite)