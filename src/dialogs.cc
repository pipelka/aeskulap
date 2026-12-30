// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap app-shell dialogs — see dialogs.hh.

#include "dialogs.hh"

#include <giomm/file.h>
#include <glibmm/dispatcher.h>
#include <glibmm/i18n.h>
#include <glibmm/main.h>
#include <gtkmm/aboutdialog.h>
#include <gtkmm/button.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/comboboxtext.h>
#include <gtkmm/entry.h>
#include <gtkmm/filechooserdialog.h>
#include <gtkmm/filefilter.h>
#include <gtkmm/grid.h>
#include <gtkmm/messagedialog.h>
#include <gtkmm/signallistitemfactory.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/stack.h>
#include <gtkmm/stackswitcher.h>

#include <algorithm>
#include <thread>
#include <tuple>
#include <utility>

#include "imagepool/network.hh"

namespace {

constexpr const char* kResourcePrefix = "/org/aeskulap/Aeskulap/ui/";

/// Response id used by the window/level dialogs for "Apply"/"Add".
constexpr int kResponseApply = 1;

/// Runs @a dialog modally and returns the response id. GTK4 removed
/// gtk_dialog_run(), and gtkmm 4.8's Gtk::Dialog accordingly has no run();
/// this nested-main-loop wrapper is the standard replacement.
///
/// A window-manager close must end the nested loop, but the window itself
/// has to be torn down the GTK way: returning true from close-request and
/// hiding the dialog leaves an unmapped-but-alive window, which window
/// managers finish off behind GTK's back (XDestroyWindow on a live surface
/// aborts inside _gdk_surface_destroy_hierarchy on GTK 4.8/X11). So report
/// DELETE_EVENT, stop the loop and let GTK's default close handling dispose
/// the widget; the C++ wrapper only holds a reference, so its destructor
/// afterwards is a no-op (GObject dispose runs once).
int run_dialog_modal(Gtk::Dialog& dialog)
{
    int response = Gtk::ResponseType::DELETE_EVENT;
    bool wm_closed = false;
    auto loop = Glib::MainLoop::create(false);
    auto connection = dialog.signal_response().connect(
        [&response, loop](int r) {
            response = r;
            loop->quit();
        });
    auto close_connection = dialog.signal_close_request().connect(
        [&response, &wm_closed, loop]() -> bool {
            response = Gtk::ResponseType::DELETE_EVENT;
            wm_closed = true;
            loop->quit();
            return false;  // not handled: let GTK dispose the window
        },
        false);
    dialog.show();
    loop->run();
    connection.disconnect();
    close_connection.disconnect();
    if (!wm_closed)
        dialog.hide();  // button path: the window is still alive
    return response;
}

/// Character sets offered by the old GConf schema (aeskulap.schemas).
const std::vector<const char*> kCharacterSets = {
    "ISO_IR 6",   "ISO_IR 100", "ISO_IR 101", "ISO_IR 109", "ISO_IR 110",
    "ISO_IR 144", "ISO_IR 127", "ISO_IR 126", "ISO_IR 138", "ISO_IR 148",
};

}  // namespace

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

Glib::ustring format_dicom_date(const Glib::ustring& date)
{
    if (date.size() == 8 && date.find_first_not_of("0123456789") == Glib::ustring::npos) {
        return date.substr(0, 4) + "-" + date.substr(4, 2) + "-" + date.substr(6, 2);
    }
    return date;
}

Glib::RefPtr<Gtk::ColumnViewColumn> make_text_column(
    const Glib::ustring& title,
    const std::function<Glib::ustring(std::size_t)>& getter)
{
    auto factory = Gtk::SignalListItemFactory::create();

    factory->signal_setup().connect([](const Glib::RefPtr<Gtk::ListItem>& item) {
        auto label = Gtk::make_managed<Gtk::Label>();
        label->set_xalign(0.0);
        label->set_ellipsize(Pango::EllipsizeMode::END);
        label->set_margin_start(6);
        label->set_margin_end(6);
        item->set_child(*label);
    });

    factory->signal_bind().connect([getter](const Glib::RefPtr<Gtk::ListItem>& item) {
        const auto pos = item->get_position();
        if (auto* label = dynamic_cast<Gtk::Label*>(item->get_child())) {
            label->set_text(getter(static_cast<std::size_t>(pos)));
        }
    });

    return Gtk::ColumnViewColumn::create(title, factory);
}

void show_message_dialog(Gtk::Window* parent, Gtk::MessageType type,
                         const Glib::ustring& primary,
                         const Glib::ustring& secondary)
{
    std::unique_ptr<Gtk::MessageDialog> dialog;
    if (parent != nullptr) {
        dialog = std::make_unique<Gtk::MessageDialog>(
            *parent, primary, false, type, Gtk::ButtonsType::OK, true);
    } else {
        dialog = std::make_unique<Gtk::MessageDialog>(
            primary, false, type, Gtk::ButtonsType::OK, true);
    }
    if (!secondary.empty())
        dialog->set_secondary_text(secondary);
    run_dialog_modal(*dialog);
}

void show_about_dialog(Gtk::Window& parent)
{
    Gtk::AboutDialog dialog;
    dialog.set_transient_for(parent);
    dialog.set_program_name("Aeskulap");
    dialog.set_version("0.3.0");
    dialog.set_logo_icon_name("aeskulap");
    dialog.set_copyright("Copyright © 2005-2026 the Aeskulap authors");
    dialog.set_comments(gettext("Medical image viewer and DICOM network client"));
    dialog.set_website("https://github.com/pipelka/aeskulap");
    dialog.set_website_label("github.com/pipelka/aeskulap");
    dialog.set_license_type(Gtk::License::GPL_2_0);
    // GtkAboutDialog in GTK4 has no separate contributors field (the
    // property was dropped from the C API); the authors list is what the
    // Credits tab shows, so the AI-assisted rewrite is credited there.
    dialog.set_authors({
        "Alexander Pipelka",
        "OpenCode coding agent (radiance/coding) - 0.3.0 rewrite implementation",
    });
    // GtkAboutDialog is a plain Window (no response ids), so block on a
    // nested main loop. Like run_dialog_modal(): on a WM close, stop the
    // loop and let GTK's default handling dispose the window (returning
    // true and hiding instead triggers a WM-driven XDestroyWindow on a
    // live surface, aborting inside GDK on GTK 4.8/X11).
    dialog.set_modal(true);
    auto loop = Glib::MainLoop::create(false);
    auto wm_closed = false;
    auto close_connection = dialog.signal_close_request().connect(
        [&loop, &wm_closed]() -> bool {
            wm_closed = true;
            loop->quit();
            return false;  // not handled: let GTK dispose the window
        },
        false);
    dialog.show();
    loop->run();
    close_connection.disconnect();
    if (!wm_closed)
        dialog.hide();
}

std::vector<std::string> choose_dicom_files(Gtk::Window& parent,
                                            const Glib::ustring& title,
                                            bool multiple)
{
    std::vector<std::string> result;

    Gtk::FileChooserDialog dialog(parent, title, Gtk::FileChooser::Action::OPEN);
    dialog.set_select_multiple(multiple);

    auto filter_dicom = Gtk::FileFilter::create();
    filter_dicom->set_name(gettext("DICOM files"));
    filter_dicom->add_pattern("*.dcm");
    filter_dicom->add_pattern("*.DCM");
    filter_dicom->add_pattern("*.ime");
    dialog.add_filter(filter_dicom);

    auto filter_any = Gtk::FileFilter::create();
    filter_any->set_name(gettext("All files"));
    filter_any->add_pattern("*");
    dialog.add_filter(filter_any);

    const int response = run_dialog_modal(dialog);
    if (response == Gtk::ResponseType::CANCEL ||
        response == Gtk::ResponseType::DELETE_EVENT) {
        return result;
    }

    if (multiple) {
        auto files = dialog.get_files();
        for (auto i = 0U; i < files->get_n_items(); ++i) {
            auto file = std::dynamic_pointer_cast<Gio::File>(files->get_object(i));
            if (file && !file->get_path().empty())
                result.push_back(file->get_path());
        }
    } else {
        auto file = dialog.get_file();
        if (file && !file->get_path().empty())
            result.push_back(file->get_path());
    }
    return result;
}

// ---------------------------------------------------------------------------
// ProgressDialog
// ---------------------------------------------------------------------------

ProgressDialog::ProgressDialog(Gtk::Window& parent)
    : m_dialog(gettext("Please wait"), parent, true, true)
{
    // The progress dialog is transient: closing it (X button) must not
    // destroy the underlying GObject while end()/update() still use it.
    m_dialog.signal_close_request().connect(
        []() -> bool { return true; }, false);

    auto box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 12);
    box->set_margin_start(18);
    box->set_margin_end(18);
    box->set_margin_top(12);
    box->set_margin_bottom(12);

    m_label.set_xalign(0.0);
    m_label.set_text(gettext("Working…"));
    box->append(m_label);

    m_bar.set_fraction(0.0);
    m_bar.set_show_text(true);
    box->append(m_bar);

    m_dialog.get_content_area()->append(*box);
}

void ProgressDialog::begin(const Glib::ustring& message)
{
    m_label.set_text(message);
    m_bar.set_fraction(0.0);
    m_dialog.show();
}

void ProgressDialog::update(int done, int total, const Glib::ustring& message)
{
    m_label.set_text(message);
    if (total > 0) {
        m_bar.set_fraction(std::clamp(static_cast<double>(done) / total, 0.0, 1.0));
    } else {
        m_bar.pulse();
    }
}

void ProgressDialog::end()
{
    m_dialog.hide();
}

// ---------------------------------------------------------------------------
// SettingsDialog
// ---------------------------------------------------------------------------

SettingsDialog::SettingsDialog(Gtk::Window& parent)
    : m_dialog(gettext("Preferences"), parent, true, true)
{
    m_builder = Gtk::Builder::create_from_resource(
        Glib::ustring(kResourcePrefix) + "settingsdialog.ui");

    auto* content = m_builder->get_widget<Gtk::Box>("content");
    if (content != nullptr)
        m_dialog.get_content_area()->append(*content);

    // Stack page names/titles.
    auto* stack = m_builder->get_widget<Gtk::Stack>("stack");
    auto* switcher = m_builder->get_widget<Gtk::StackSwitcher>("stack_switcher");
    if (stack != nullptr && switcher != nullptr) {
        switcher->set_stack(*stack);
        const auto set_page = [&](const char* id, const char* name,
                                  const Glib::ustring& title) {
            auto* page = m_builder->get_widget<Gtk::Box>(id);
            if (page != nullptr) {
                auto page_obj = stack->get_page(*page);
                page_obj->set_name(name);
                page_obj->set_title(title);
            }
        };
        set_page("page_local", "local", gettext("Local DICOM"));
        set_page("page_servers", "servers", gettext("Servers"));
        set_page("page_presets", "presets", gettext("Window/Level"));
        set_page("page_interface", "interface", gettext("Interface"));
    }

    // --- Local DICOM page ---
    m_entry_local_aet = m_builder->get_widget<Gtk::Entry>("entry_local_aet");
    m_spin_local_port = m_builder->get_widget<Gtk::SpinButton>("spin_local_port");
    m_combo_encoding = m_builder->get_widget<Gtk::ComboBoxText>("combo_encoding");
    if (m_spin_local_port != nullptr) {
        m_spin_local_port->set_range(1, 65535);
        m_spin_local_port->set_digits(0);
    }
    if (m_combo_encoding != nullptr) {
        for (const auto* cs : kCharacterSets)
            m_combo_encoding->append(cs);
    }

    // --- Interface page ---
    m_spin_filmstrip_size =
        m_builder->get_widget<Gtk::SpinButton>("spin_filmstrip_size");
    if (m_spin_filmstrip_size != nullptr) {
        m_spin_filmstrip_size->set_range(Aeskulap::Settings::kMinFilmstripThumbnailSize,
                                         Aeskulap::Settings::kMaxFilmstripThumbnailSize);
        m_spin_filmstrip_size->set_digits(0);
        m_spin_filmstrip_size->set_increments(16, 80);
    }

    // --- Servers page ---
    m_entry_server_name = m_builder->get_widget<Gtk::Entry>("entry_server_name");
    m_entry_server_host = m_builder->get_widget<Gtk::Entry>("entry_server_host");
    m_spin_server_port = m_builder->get_widget<Gtk::SpinButton>("spin_server_port");
    m_entry_server_aet = m_builder->get_widget<Gtk::Entry>("entry_server_aet");
    m_entry_server_group = m_builder->get_widget<Gtk::Entry>("entry_server_group");
    m_check_server_lossy = m_builder->get_widget<Gtk::CheckButton>("check_server_lossy");
    m_check_server_relational =
        m_builder->get_widget<Gtk::CheckButton>("check_server_relational");
    m_label_echo_status = m_builder->get_widget<Gtk::Label>("label_echo_status");
    if (m_spin_server_port != nullptr) {
        m_spin_server_port->set_range(1, 65535);
        m_spin_server_port->set_digits(0);
    }

    m_server_store = Gio::ListStore<StoreItem>::create();
    m_server_selection = Gtk::SingleSelection::create(m_server_store);
    if (auto* list = m_builder->get_widget<Gtk::ColumnView>("serverlist")) {
        list->set_model(m_server_selection);
        list->append_column(make_text_column(
            gettext("Name"), [this](std::size_t i) {
                return i < m_servers.size() ? Glib::ustring(m_servers[i].title)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Hostname"), [this](std::size_t i) {
                return i < m_servers.size() ? Glib::ustring(m_servers[i].hostname)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Port"), [this](std::size_t i) {
                return i < m_servers.size()
                           ? Glib::ustring::format(m_servers[i].port)
                           : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("AE title"), [this](std::size_t i) {
                return i < m_servers.size() ? Glib::ustring(m_servers[i].aeTitle)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Group"), [this](std::size_t i) {
                return i < m_servers.size() ? Glib::ustring(m_servers[i].group)
                                            : Glib::ustring();
            }));
    }
    m_server_selection->signal_selection_changed().connect(
        [this](guint, guint) { on_server_selection_changed(); });

    if (auto* button = m_builder->get_widget<Gtk::Button>("server_add")) {
        button->signal_clicked().connect([this]() {
            if (m_selected_server != std::size_t(-1))
                apply_server_fields(m_selected_server);
            Aeskulap::Server server;
            server.title = gettext("New server");
            server.port = 104;
            m_servers.push_back(server);
            refresh_server_list();
            m_server_selection->set_selected(
                static_cast<guint>(m_servers.size() - 1));
        });
    }
    if (auto* button = m_builder->get_widget<Gtk::Button>("server_remove")) {
        button->signal_clicked().connect([this]() {
            if (m_selected_server == std::size_t(-1) || m_selected_server >= m_servers.size())
                return;
            m_servers.erase(m_servers.begin() + static_cast<std::ptrdiff_t>(m_selected_server));
            m_selected_server = std::size_t(-1);
            refresh_server_list();
        });
    }
    if (auto* button = m_builder->get_widget<Gtk::Button>("server_echo")) {
        button->signal_clicked().connect([this]() { on_server_echo(); });
    }

    // --- Presets page ---
    m_entry_preset_name = m_builder->get_widget<Gtk::Entry>("entry_preset_name");
    m_entry_preset_modality = m_builder->get_widget<Gtk::Entry>("entry_preset_modality");
    m_entry_preset_description =
        m_builder->get_widget<Gtk::Entry>("entry_preset_description");
    m_spin_preset_center = m_builder->get_widget<Gtk::SpinButton>("spin_preset_center");
    m_spin_preset_width = m_builder->get_widget<Gtk::SpinButton>("spin_preset_width");
    for (auto* spin : {m_spin_preset_center, m_spin_preset_width}) {
        if (spin != nullptr) {
            spin->set_range(-32768, 32768);
            spin->set_digits(0);
        }
    }

    m_preset_store = Gio::ListStore<StoreItem>::create();
    m_preset_selection = Gtk::SingleSelection::create(m_preset_store);
    if (auto* list = m_builder->get_widget<Gtk::ColumnView>("presetlist")) {
        list->set_model(m_preset_selection);
        list->append_column(make_text_column(
            gettext("Name"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].name)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Modality"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].modality)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Description"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].description)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Center"), [this](std::size_t i) {
                return i < m_presets.size()
                           ? Glib::ustring::format(m_presets[i].center)
                           : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Width"), [this](std::size_t i) {
                return i < m_presets.size()
                           ? Glib::ustring::format(m_presets[i].width)
                           : Glib::ustring();
            }));
    }
    m_preset_selection->signal_selection_changed().connect(
        [this](guint, guint) { on_preset_selection_changed(); });

    if (auto* button = m_builder->get_widget<Gtk::Button>("preset_add")) {
        button->signal_clicked().connect([this]() {
            if (m_selected_preset != std::size_t(-1))
                apply_preset_fields(m_selected_preset);
            Aeskulap::WindowLevelPreset preset;
            preset.name = gettext("New preset");
            m_presets.push_back(preset);
            refresh_preset_list();
            m_preset_selection->set_selected(
                static_cast<guint>(m_presets.size() - 1));
        });
    }
    if (auto* button = m_builder->get_widget<Gtk::Button>("preset_remove")) {
        button->signal_clicked().connect([this]() {
            if (m_selected_preset == std::size_t(-1) ||
                m_selected_preset >= m_presets.size())
                return;
            m_presets.erase(
                m_presets.begin() + static_cast<std::ptrdiff_t>(m_selected_preset));
            m_selected_preset = std::size_t(-1);
            refresh_preset_list();
        });
    }

    m_dialog.add_button(gettext("_Cancel"), Gtk::ResponseType::CANCEL);
    m_dialog.add_button(gettext("_OK"), Gtk::ResponseType::OK);
    m_dialog.set_default_response(Gtk::ResponseType::OK);
}

bool SettingsDialog::run()
{
    load_from_settings();
    const int response = run_dialog_modal(m_dialog);
    if (response == Gtk::ResponseType::OK) {
        save_to_settings();
        return true;
    }
    return false;
}

void SettingsDialog::load_from_settings()
{
    auto& settings = Aeskulap::Settings::instance();

    if (m_entry_local_aet != nullptr)
        m_entry_local_aet->set_text(settings.localAeTitle());
    if (m_spin_local_port != nullptr)
        m_spin_local_port->set_value(settings.localPort());
    if (m_combo_encoding != nullptr) {
        const auto encoding = settings.encoding();
        m_combo_encoding->remove_all();
        bool found = false;
        for (const auto* cs : kCharacterSets) {
            m_combo_encoding->append(cs);
            if (encoding == cs)
                found = true;
        }
        if (!found && !encoding.empty())
            m_combo_encoding->append(encoding);
        m_combo_encoding->set_active_text(encoding.empty() ? "ISO_IR 100" : encoding);
    }
    if (m_spin_filmstrip_size != nullptr)
        m_spin_filmstrip_size->set_value(settings.filmstripThumbnailSize());

    m_servers = settings.servers();
    m_presets = settings.presets();
    m_selected_server = std::size_t(-1);
    m_selected_preset = std::size_t(-1);
    refresh_server_list();
    refresh_preset_list();
}

void SettingsDialog::save_to_settings()
{
    auto& settings = Aeskulap::Settings::instance();

    if (m_selected_server != std::size_t(-1))
        apply_server_fields(m_selected_server);
    if (m_selected_preset != std::size_t(-1))
        apply_preset_fields(m_selected_preset);

    const auto old_aet = settings.localAeTitle();
    const auto old_port = settings.localPort();

    if (m_entry_local_aet != nullptr)
        settings.setLocalAeTitle(m_entry_local_aet->get_text());
    if (m_spin_local_port != nullptr)
        settings.setLocalPort(static_cast<unsigned int>(m_spin_local_port->get_value()));
    if (m_combo_encoding != nullptr) {
        const auto text = m_combo_encoding->get_active_text();
        if (!text.empty())
            settings.setEncoding(text);
    }
    if (m_spin_filmstrip_size != nullptr)
        settings.setFilmstripThumbnailSize(
            static_cast<int>(m_spin_filmstrip_size->get_value()));

    // Replace the server/preset lists wholesale.
    for (std::size_t i = settings.servers().size(); i > 0; --i)
        settings.removeServer(i - 1);
    for (const auto& server : m_servers)
        settings.addServer(server);

    for (std::size_t i = settings.presets().size(); i > 0; --i)
        settings.removePreset(i - 1);
    for (const auto& preset : m_presets)
        settings.addPreset(preset);

    settings.save();

    // The C-MOVE listener binds to the local AE title/port; restart it so
    // changes take effect immediately (Network exposes this for exactly
    // this purpose).
    if (old_aet != settings.localAeTitle() || old_port != settings.localPort()) {
        auto& network = Aeskulap::Network::instance();
        const bool was_running = network.listenerRunning();
        if (was_running)
            network.stopListener();
        network.startListener();
    }
}

void SettingsDialog::refresh_server_list()
{
    m_server_store->remove_all();
    for (std::size_t i = 0; i < m_servers.size(); ++i)
        m_server_store->append(std::make_shared<StoreItem>());
}

void SettingsDialog::refresh_preset_list()
{
    m_preset_store->remove_all();
    for (std::size_t i = 0; i < m_presets.size(); ++i)
        m_preset_store->append(std::make_shared<StoreItem>());
}

void SettingsDialog::on_server_selection_changed()
{
    if (m_selected_server != std::size_t(-1))
        apply_server_fields(m_selected_server);

    const auto selected = m_server_selection->get_selected();
    const auto count = m_server_store->get_n_items();
    if (selected < count) {
        m_selected_server = selected;
        fill_server_fields(m_selected_server);
    } else {
        m_selected_server = std::size_t(-1);
    }
}

void SettingsDialog::on_preset_selection_changed()
{
    if (m_selected_preset != std::size_t(-1))
        apply_preset_fields(m_selected_preset);

    const auto selected = m_preset_selection->get_selected();
    const auto count = m_preset_store->get_n_items();
    if (selected < count) {
        m_selected_preset = selected;
        fill_preset_fields(m_selected_preset);
    } else {
        m_selected_preset = std::size_t(-1);
    }
}

void SettingsDialog::apply_server_fields(std::size_t index)
{
    if (index >= m_servers.size())
        return;
    auto& server = m_servers[index];
    if (m_entry_server_name != nullptr)
        server.title = m_entry_server_name->get_text();
    if (m_entry_server_host != nullptr)
        server.hostname = m_entry_server_host->get_text();
    if (m_spin_server_port != nullptr)
        server.port = static_cast<unsigned int>(m_spin_server_port->get_value());
    if (m_entry_server_aet != nullptr)
        server.aeTitle = m_entry_server_aet->get_text();
    if (m_entry_server_group != nullptr)
        server.group = m_entry_server_group->get_text();
    if (m_check_server_lossy != nullptr)
        server.lossy = m_check_server_lossy->get_active();
    if (m_check_server_relational != nullptr)
        server.relational = m_check_server_relational->get_active();
}

void SettingsDialog::fill_server_fields(std::size_t index)
{
    if (index >= m_servers.size())
        return;
    const auto& server = m_servers[index];
    if (m_entry_server_name != nullptr)
        m_entry_server_name->set_text(server.title);
    if (m_entry_server_host != nullptr)
        m_entry_server_host->set_text(server.hostname);
    if (m_spin_server_port != nullptr)
        m_spin_server_port->set_value(server.port);
    if (m_entry_server_aet != nullptr)
        m_entry_server_aet->set_text(server.aeTitle);
    if (m_entry_server_group != nullptr)
        m_entry_server_group->set_text(server.group);
    if (m_check_server_lossy != nullptr)
        m_check_server_lossy->set_active(server.lossy);
    if (m_check_server_relational != nullptr)
        m_check_server_relational->set_active(server.relational);
    if (m_label_echo_status != nullptr)
        m_label_echo_status->set_text({});
}

void SettingsDialog::apply_preset_fields(std::size_t index)
{
    if (index >= m_presets.size())
        return;
    auto& preset = m_presets[index];
    if (m_entry_preset_name != nullptr)
        preset.name = m_entry_preset_name->get_text();
    if (m_entry_preset_modality != nullptr)
        preset.modality = m_entry_preset_modality->get_text();
    if (m_entry_preset_description != nullptr)
        preset.description = m_entry_preset_description->get_text();
    if (m_spin_preset_center != nullptr)
        preset.center = m_spin_preset_center->get_value();
    if (m_spin_preset_width != nullptr)
        preset.width = m_spin_preset_width->get_value();
}

void SettingsDialog::fill_preset_fields(std::size_t index)
{
    if (index >= m_presets.size())
        return;
    const auto& preset = m_presets[index];
    if (m_entry_preset_name != nullptr)
        m_entry_preset_name->set_text(preset.name);
    if (m_entry_preset_modality != nullptr)
        m_entry_preset_modality->set_text(preset.modality);
    if (m_entry_preset_description != nullptr)
        m_entry_preset_description->set_text(preset.description);
    if (m_spin_preset_center != nullptr)
        m_spin_preset_center->set_value(preset.center);
    if (m_spin_preset_width != nullptr)
        m_spin_preset_width->set_value(preset.width);
}

void SettingsDialog::on_server_echo()
{
    if (m_selected_server == std::size_t(-1) || m_selected_server >= m_servers.size()) {
        show_message_dialog(&m_dialog, Gtk::MessageType::WARNING,
                            gettext("Select a server first."));
        return;
    }
    apply_server_fields(m_selected_server);
    const Aeskulap::Server server = m_servers[m_selected_server];

    if (m_label_echo_status != nullptr)
        m_label_echo_status->set_text(gettext("Testing…"));

    // The dispatcher is kept alive in m_echo_dispatcher until the result
    // handler has run on the main thread.
    m_echo_dispatcher = std::make_shared<Glib::Dispatcher>();
    auto dispatcher = m_echo_dispatcher;
    auto result = std::make_shared<std::tuple<bool, std::string>>();

    dispatcher->connect([this, dispatcher, result]() {
        m_echo_dispatcher.reset();
        if (m_label_echo_status == nullptr)
            return;
        const auto& [ok, error] = *result;
        m_label_echo_status->set_text(
            ok ? gettext("C-ECHO successful")
               : gettext("C-ECHO failed: ") + error);
    });

    std::thread([server, dispatcher, result]() {
        std::string error;
        const bool ok = Aeskulap::Network::instance().echo(server, &error);
        *result = std::make_tuple(ok, std::move(error));
        dispatcher->emit();
    }).detach();
}

// ---------------------------------------------------------------------------
// WindowLevelDialog
// ---------------------------------------------------------------------------

WindowLevelDialog::WindowLevelDialog(Gtk::Window& parent)
    : m_dialog(gettext("Window/Level Presets"), parent, true, true),
      m_add_dialog(gettext("Add Window/Level Preset"), parent, true, true)
{
    m_builder = Gtk::Builder::create_from_resource(
        Glib::ustring(kResourcePrefix) + "windowleveldialog.ui");

    auto* content = m_builder->get_widget<Gtk::Box>("content");
    if (content != nullptr)
        m_dialog.get_content_area()->append(*content);

    auto* add_content = m_builder->get_widget<Gtk::Grid>("add_content");
    if (add_content != nullptr)
        m_add_dialog.get_content_area()->append(*add_content);

    m_entry_add_name = m_builder->get_widget<Gtk::Entry>("entry_add_name");
    m_entry_add_description = m_builder->get_widget<Gtk::Entry>("entry_add_description");
    m_entry_add_modality = m_builder->get_widget<Gtk::Entry>("entry_add_modality");
    m_spin_add_width = m_builder->get_widget<Gtk::SpinButton>("spin_add_width");
    m_spin_add_center = m_builder->get_widget<Gtk::SpinButton>("spin_add_center");
    for (auto* spin : {m_spin_add_width, m_spin_add_center}) {
        if (spin != nullptr) {
            spin->set_range(-32768, 32768);
            spin->set_digits(0);
        }
    }

    m_store = Gio::ListStore<StoreItem>::create();
    m_selection = Gtk::SingleSelection::create(m_store);
    if (auto* list = m_builder->get_widget<Gtk::ColumnView>("presetlist")) {
        list->set_model(m_selection);
        list->append_column(make_text_column(
            gettext("Name"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].name)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Modality"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].modality)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Description"), [this](std::size_t i) {
                return i < m_presets.size() ? Glib::ustring(m_presets[i].description)
                                            : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Center"), [this](std::size_t i) {
                return i < m_presets.size()
                           ? Glib::ustring::format(m_presets[i].center)
                           : Glib::ustring();
            }));
        list->append_column(make_text_column(
            gettext("Width"), [this](std::size_t i) {
                return i < m_presets.size()
                           ? Glib::ustring::format(m_presets[i].width)
                           : Glib::ustring();
            }));
    }

    if (auto* button = m_builder->get_widget<Gtk::Button>("wl_add")) {
        button->signal_clicked().connect([this]() { on_add_preset(); });
    }
    if (auto* button = m_builder->get_widget<Gtk::Button>("wl_remove")) {
        button->signal_clicked().connect([this]() { on_remove_preset(); });
    }

    m_dialog.add_button(gettext("_Close"), Gtk::ResponseType::CANCEL);
    auto* apply_button =
        m_dialog.add_button(gettext("_Apply"), kResponseApply);
    apply_button->set_sensitive(false);
    m_selection->signal_selection_changed().connect(
        [this, apply_button](guint, guint) {
            apply_button->set_sensitive(
                m_selection->get_selected() != G_MAXUINT);
        });

    m_add_dialog.add_button(gettext("_Cancel"), Gtk::ResponseType::CANCEL);
    m_add_dialog.add_button(gettext("_Add"), kResponseApply);
    m_add_dialog.set_default_response(kResponseApply);
}

bool WindowLevelDialog::run(Aeskulap::WindowLevelPreset* out)
{
    m_presets = Aeskulap::Settings::instance().presets();
    refresh_list();

    const int response = run_dialog_modal(m_dialog);
    if (response == kResponseApply) {
        const auto selected = m_selection->get_selected();
        if (selected < m_store->get_n_items() && selected < m_presets.size()) {
            *out = m_presets[selected];
            return true;
        }
    }
    return false;
}

void WindowLevelDialog::refresh_list()
{
    m_store->remove_all();
    for (std::size_t i = 0; i < m_presets.size(); ++i)
        m_store->append(std::make_shared<StoreItem>());
    if (!m_presets.empty())
        m_selection->set_selected(0);
}

void WindowLevelDialog::on_add_preset()
{
    if (m_entry_add_name != nullptr)
        m_entry_add_name->set_text({});
    if (m_entry_add_description != nullptr)
        m_entry_add_description->set_text({});
    if (m_entry_add_modality != nullptr)
        m_entry_add_modality->set_text({});
    if (m_spin_add_width != nullptr)
        m_spin_add_width->set_value(0);
    if (m_spin_add_center != nullptr)
        m_spin_add_center->set_value(0);

    if (run_dialog_modal(m_add_dialog) != kResponseApply)
        return;

    Aeskulap::WindowLevelPreset preset;
    if (m_entry_add_name != nullptr)
        preset.name = m_entry_add_name->get_text();
    if (m_entry_add_description != nullptr)
        preset.description = m_entry_add_description->get_text();
    if (m_entry_add_modality != nullptr)
        preset.modality = m_entry_add_modality->get_text();
    if (m_spin_add_width != nullptr)
        preset.width = m_spin_add_width->get_value();
    if (m_spin_add_center != nullptr)
        preset.center = m_spin_add_center->get_value();
    if (preset.name.empty())
        preset.name = preset.description.empty() ? gettext("Preset") : preset.description;

    auto& settings = Aeskulap::Settings::instance();
    settings.addPreset(preset);
    settings.save();
    m_presets = settings.presets();
    refresh_list();
    m_selection->set_selected(static_cast<guint>(m_presets.size() - 1));
}

void WindowLevelDialog::on_remove_preset()
{
    const auto selected = m_selection->get_selected();
    if (selected >= m_presets.size())
        return;

    auto& settings = Aeskulap::Settings::instance();
    settings.removePreset(selected);
    settings.save();
    m_presets = settings.presets();
    refresh_list();
}