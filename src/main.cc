// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap — open source DICOM viewer.
//
// Skeleton entry point (Phase 0). Owned by the app-shell agent:
// - load data/ui/mainwindow.ui via Gtk::Builder::create_from_resource
// - wire Gio::Menu/Gio::SimpleAction GMenu model
// - populate the study list from Pool::instance() and network query results
// - dialogs: settings, window/level presets, about, progress

#include <gtkmm/application.h>
#include <gtkmm/applicationwindow.h>

#include "imagepool/network.hh"
#include "imagepool/pool.hh"

int main(int argc, char* argv[])
{
    // Boot the DICOM environment (codec registration happens here once the
    // dicom-core agent implements Pool::init()).
    Aeskulap::Pool::instance().init();

    auto app = Gtk::Application::create("org.aeskulap.Aeskulap");

    // The skeleton window is replaced by the Builder-based main window.
    app->signal_activate().connect([app]() {
        static Glib::RefPtr<Gtk::ApplicationWindow> window;
        if (!window) {
            window = Glib::RefPtr<Gtk::ApplicationWindow>(new Gtk::ApplicationWindow(app));
            window->set_title("Aeskulap Viewer (rewrite skeleton)");
            window->set_default_size(800, 600);
        }
        window->present();
    });

    int result = app->run(argc, argv);

    Aeskulap::Pool::instance().close();
    return result;
}