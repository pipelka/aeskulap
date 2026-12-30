// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap app-shell dialogs: progress, preferences, window/level
// presets, about box, plus small UI helpers shared with the main window.
//
// The dialog bodies come from data/ui/*.ui (GResource) and are assembled
// into Gtk::Dialog objects here; response buttons are added in C++.

#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <giomm/liststore.h>
#include <glibmm/dispatcher.h>
#include <glibmm/refptr.h>
#include <gtkmm/builder.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/columnview.h>
#include <gtkmm/comboboxtext.h>
#include <gtkmm/dialog.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/progressbar.h>
#include <gtkmm/singleselection.h>
#include <gtkmm/spinbutton.h>
#include <sigc++/sigc++.h>

#include "configuration/settings.hh"

/// Marker item for Gio::ListStore.
///
/// The row payload lives in the owning window's/dialog's parallel vector
/// and rows are looked up by Gtk::ListItem::get_position() in the item
/// factory's bind handler. The GObject itself is only ever held by the
/// list store (it is a plain Glib::Object without a registered GType and
/// must never be re-wrapped into C++ via Gtk::ListItem::get_item()).
class StoreItem : public Glib::Object {
public:
    StoreItem() = default;
};

/// Modal progress dialog driven by the Pool/Network Progress callbacks.
///
/// Worker threads report via Glib::Dispatcher; begin()/update()/end()
/// must only be called on the main thread.
class ProgressDialog {
public:
    explicit ProgressDialog(Gtk::Window& parent);

    /// Show the dialog (modal) with an initial message.
    void begin(const Glib::ustring& message);
    /// Update message + fraction. `total <= 0` switches to pulsing.
    void update(int done, int total, const Glib::ustring& message);
    /// Hide the dialog.
    void end();

private:
    Gtk::Dialog m_dialog;
    Gtk::Label m_label;
    Gtk::ProgressBar m_bar;
};

/// Preferences: local DICOM entity, server list, window/level presets.
class SettingsDialog {
public:
    explicit SettingsDialog(Gtk::Window& parent);

    /// Run modally. Returns true when the user pressed OK; the changes
    /// are then persisted via Settings::save().
    bool run();

private:
    void load_from_settings();
    void save_to_settings();

    void refresh_server_list();
    void refresh_preset_list();
    void on_server_selection_changed();
    void on_preset_selection_changed();
    void on_server_echo();
    void apply_server_fields(std::size_t index);
    void fill_server_fields(std::size_t index);
    void apply_preset_fields(std::size_t index);
    void fill_preset_fields(std::size_t index);

    Gtk::Dialog m_dialog;
    Glib::RefPtr<Gtk::Builder> m_builder;

    // --- Local DICOM page ---
    Gtk::Entry* m_entry_local_aet = nullptr;
    Gtk::SpinButton* m_spin_local_port = nullptr;
    Gtk::ComboBoxText* m_combo_encoding = nullptr;

    // --- Interface page ---
    Gtk::SpinButton* m_spin_filmstrip_size = nullptr;

    // --- Servers page ---
    Glib::RefPtr<Gio::ListStore<StoreItem>> m_server_store;
    Glib::RefPtr<Gtk::SingleSelection> m_server_selection;
    std::vector<Aeskulap::Server> m_servers;
    std::size_t m_selected_server = std::size_t(-1);
    Gtk::Entry* m_entry_server_name = nullptr;
    Gtk::Entry* m_entry_server_host = nullptr;
    Gtk::SpinButton* m_spin_server_port = nullptr;
    Gtk::Entry* m_entry_server_aet = nullptr;
    Gtk::Entry* m_entry_server_group = nullptr;
    Gtk::CheckButton* m_check_server_lossy = nullptr;
    Gtk::CheckButton* m_check_server_relational = nullptr;
    Gtk::Label* m_label_echo_status = nullptr;
    Glib::RefPtr<Glib::Dispatcher> m_echo_dispatcher;

    // --- Presets page ---
    Glib::RefPtr<Gio::ListStore<StoreItem>> m_preset_store;
    Glib::RefPtr<Gtk::SingleSelection> m_preset_selection;
    std::vector<Aeskulap::WindowLevelPreset> m_presets;
    std::size_t m_selected_preset = std::size_t(-1);
    Gtk::Entry* m_entry_preset_name = nullptr;
    Gtk::Entry* m_entry_preset_modality = nullptr;
    Gtk::Entry* m_entry_preset_description = nullptr;
    Gtk::SpinButton* m_spin_preset_center = nullptr;
    Gtk::SpinButton* m_spin_preset_width = nullptr;
};

/// Window/level preset chooser with add/remove; "Apply" returns the
/// chosen preset.
class WindowLevelDialog {
public:
    WindowLevelDialog(Gtk::Window& parent);

    /// Run modally. On Apply with a selected preset, stores it in *out
    /// and returns true.
    bool run(Aeskulap::WindowLevelPreset* out);

private:
    void refresh_list();
    void on_add_preset();
    void on_remove_preset();

    Gtk::Dialog m_dialog;
    Gtk::Dialog m_add_dialog;
    Glib::RefPtr<Gtk::Builder> m_builder;

    Glib::RefPtr<Gio::ListStore<StoreItem>> m_store;
    Glib::RefPtr<Gtk::SingleSelection> m_selection;
    std::vector<Aeskulap::WindowLevelPreset> m_presets;

    Gtk::Entry* m_entry_add_name = nullptr;
    Gtk::Entry* m_entry_add_description = nullptr;
    Gtk::Entry* m_entry_add_modality = nullptr;
    Gtk::SpinButton* m_spin_add_width = nullptr;
    Gtk::SpinButton* m_spin_add_center = nullptr;
};

/// The application's about box.
void show_about_dialog(Gtk::Window& parent);

/// Open-file chooser (DICOM files). Returns the selected paths (empty
/// when cancelled). `multiple` allows multi-selection.
std::vector<std::string> choose_dicom_files(Gtk::Window& parent,
                                            const Glib::ustring& title,
                                            bool multiple = false);

/// Simple modal message dialog.
void show_message_dialog(Gtk::Window* parent, Gtk::MessageType type,
                         const Glib::ustring& primary,
                         const Glib::ustring& secondary = {});

/// A ColumnView text column whose factory renders row text obtained
/// from `getter(position)`. The factory reads the position from the
/// Gtk::ListItem, so the caller keeps the row data in a parallel vector
/// that mirrors its Gio::ListStore (see StoreItem).
Glib::RefPtr<Gtk::ColumnViewColumn> make_text_column(
    const Glib::ustring& title,
    const std::function<Glib::ustring(std::size_t)>& getter);

/// Format a DICOM DA value (YYYYMMDD) as YYYY-MM-DD; passes anything
/// else through unchanged.
Glib::ustring format_dicom_date(const Glib::ustring& date);