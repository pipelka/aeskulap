// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap — open source DICOM viewer. Application entry point.
//
// Owns the Gtk::Application, loads settings, boots the DICOM environment
// (Pool::init) and creates the MainWindow on activate/open. Command-line
// arguments are treated as DICOM files/DICOMDIRs (Gio::Application's
// HANDLES_OPEN).

#include <memory>
#include <string>
#include <vector>

#include <glibmm/i18n.h>
#include <gtkmm/application.h>

#include "configuration/settings.hh"
#include "imagepool/network.hh"
#include "imagepool/pool.hh"
#include "mainwindow.hh"

namespace {

/// All live windows; the last one closing quits the application.
std::vector<std::unique_ptr<MainWindow>> g_windows;

}  // namespace

int main(int argc, char* argv[])
{
    // Boot the DICOM environment (codec registration) and load the user
    // settings before any window/dialog is built.
    Aeskulap::Pool::instance().init();
    Aeskulap::Settings::instance().load();

    auto app = Gtk::Application::create(
        "org.aeskulap.Aeskulap", Gio::Application::Flags::HANDLES_OPEN);

    app->signal_activate().connect([&app]() {
        if (g_windows.empty())
            g_windows.push_back(
                std::make_unique<MainWindow>(Glib::RefPtr<Gtk::Application>(app)));
        g_windows.back()->present();
    });

    app->signal_open().connect(
        [&app](const std::vector<Glib::RefPtr<Gio::File>>& files,
               const Glib::ustring& /*hint*/) {
            if (g_windows.empty())
                g_windows.push_back(
                    std::make_unique<MainWindow>(Glib::RefPtr<Gtk::Application>(app)));
            auto* window = g_windows.back().get();
            window->present();

            std::vector<std::string> paths;
            paths.reserve(files.size());
            for (const auto& file : files) {
                if (file) {
                    const auto path = file->get_path();
                    if (!path.empty())
                        paths.push_back(path);
                }
            }
            if (!paths.empty())
                window->open_files(paths);
        });

    // Shutdown: stop the C-MOVE listener and release the DICOM codecs.
    app->signal_shutdown().connect([]() {
        Aeskulap::Network::instance().stopListener();
    });

    const int result = app->run(argc, argv);

    g_windows.clear();
    Aeskulap::Pool::instance().close();
    return result;
}