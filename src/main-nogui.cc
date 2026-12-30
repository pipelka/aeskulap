// SPDX-License-Identifier: GPL-2.0-or-later
// Headless stub used when the GUI toolkit is unavailable (see src/meson.build).
// Verifies that the non-GUI modules (configuration, imagepool) compile and
// link with the modern toolchain. The dicom-core agent extends this with a
// CLI smoke path once the loaders are implemented.

#include <cstdio>
#include <string>

#include "configuration/settings.hh"
#include "imagepool/network.hh"
#include "imagepool/pool.hh"

int main()
{
    std::printf("aeskulap rewrite skeleton (headless)\n");

    Aeskulap::Pool::instance().init();

    auto& settings = Aeskulap::Settings::instance();
    std::printf("settings file : %s\n", settings.path().c_str());
    std::printf("local AE      : %s:%u\n", settings.localAeTitle().c_str(), settings.localPort());

    std::printf("studies       : %zu\n", Aeskulap::Pool::instance().studies().size());

    Aeskulap::Pool::instance().close();
    return 0;
}