// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap main window: study browser (local pool + C-FIND results),
// viewer area (widgets::Tiler / widgets::SeriesView) and the GMenu
// action wiring. UI comes from data/ui/mainwindow.ui (GResource).

#pragma once

#include <cstddef>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <giomm/actionmap.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>
#include <giomm/simpleactiongroup.h>
#include <glibmm/dispatcher.h>
#include <gtkmm/applicationwindow.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/builder.h>
#include <gtkmm/comboboxtext.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/menubutton.h>
#include <gtkmm/paned.h>
#include <gtkmm/spinner.h>
#include <gtkmm/togglebutton.h>
#include <gtkmm/treestore.h>
#include <gtkmm/treeview.h>
#include <sigc++/sigc++.h>

#include "dialogs.hh"
#include "imagepool/network.hh"
#include "imagepool/pool.hh"
#include "widgets/display.hh"

class MainWindow : public Gtk::ApplicationWindow {
public:
    explicit MainWindow(const Glib::RefPtr<Gtk::Application>& application);
    /// Joins any still-running file loader threads, so no worker can touch
    /// the Pool/dispatchers after the window (and its state) is gone.
    ~MainWindow() override;

    /// Open the given paths as DICOM files (or DICOMDIRs, decided per
    /// path by name), e.g. from the command line.
    void open_files(const std::vector<std::string>& paths);

private:
    // --- One row of the study browser tree ---
    struct RowData {
        /// Hierarchy level of the row (study -> series -> image).
        enum Kind { Study, Series, Image };
        Kind kind = Study;
        bool is_query = false;                        ///< C-FIND result vs. pool study
        std::shared_ptr<Aeskulap::Study> study;       ///< is_query == false
        std::shared_ptr<Aeskulap::QueryResult> query; ///< is_query == true
        int series_index = -1;                        ///< Series/Image rows
        int instance_index = -1;                      ///< Image rows
    };

    // --- Setup ---
    void init_menu();
    void init_actions();
    void init_study_list();
    void init_viewer();
    void connect_signals();

    // --- Study list ---
    void rebuild_tree(std::vector<std::shared_ptr<RowData>> studies);
    void refresh_local_list();
    void fill_query_list(const std::vector<Aeskulap::QueryResult>& results);
    std::shared_ptr<RowData> row_at(const Gtk::TreeModel::iterator& iter) const;
    std::shared_ptr<RowData> selected_row() const;
    void on_tree_row_activated(const Gtk::TreeModel::Path& path);
    void on_tree_selection_changed();
    void update_action_states();

    // --- Servers ---
    void refresh_server_combo();
    /// The server selected in the combo; hostname empty when none.
    Aeskulap::Server selected_server() const;

    // --- Viewer ---
    void open_study(const std::shared_ptr<Aeskulap::Study>& study);
    void show_series(int index);
    void populate_tiler();
    void fill_tiler();
    void wire_display(Aeskulap::Display& display);
    std::vector<Aeskulap::Display*> all_displays();
    Aeskulap::WindowLevel preset_window_level(const Aeskulap::Series& series) const;
    void apply_window_level(const Aeskulap::WindowLevel& window_level,
                            Aeskulap::Display* skip);
    void set_active_tool(Aeskulap::Display::Tool tool);
    void update_tool_buttons();
    void apply_layout(int columns, int rows);
    void apply_auto_layout();

    // --- Actions ---
    void on_open_file();
    void on_open_dicomdir();
    void on_search();
    void on_clear_filters();
    void on_show_local();
    void on_echo();
    void on_fetch();
    void fetch_query_result(const std::shared_ptr<Aeskulap::QueryResult>& query);
    void on_store();
    void on_remove_study();
    void on_toggle_sidebar();
    void on_window_level();
    void on_settings();
    void on_fullscreen();
    void on_layout_action(const Glib::ustring& name);

    // --- Async loading ---
    /// A file/DICOMDIR loader thread plus a flag set when its task (and
    /// final dispatcher emit) has finished.
    struct LoadHandle {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    void load_paths_async(std::vector<std::string> paths, bool dicomdir);
    /// Join loader threads whose task has finished (called before spawning
    /// more; ~MainWindow joins whatever is left).
    void reap_load_threads();

    // --- Helpers ---
    void set_status(const Glib::ustring& text);
    void set_busy(bool busy);
    /// Create a dispatcher whose handler is kept alive (in
    /// m_active_dispatchers) until it has run once on the main thread;
    /// emit() it from a worker thread. Jobs with several progress reports
    /// manage keep/release_dispatcher() themselves instead.
    Glib::RefPtr<Glib::Dispatcher> make_dispatcher(std::function<void()> handler);
    void keep_dispatcher_alive(const Glib::RefPtr<Glib::Dispatcher>& dispatcher);
    void release_dispatcher(const Glib::RefPtr<Glib::Dispatcher>& dispatcher);

    Glib::RefPtr<Gtk::Application> m_app;
    Glib::RefPtr<Gtk::Builder> m_builder;

    // --- Widgets (owned by the Builder) ---
    Gtk::MenuButton* m_menu_button = nullptr;
    Gtk::ComboBoxText* m_combo_server = nullptr;
    Gtk::ComboBoxText* m_combo_series = nullptr;
    Gtk::Entry* m_entry_filter_name = nullptr;
    Gtk::Entry* m_entry_filter_patientid = nullptr;
    Gtk::Entry* m_entry_filter_accessionnumber = nullptr;
    Gtk::Entry* m_entry_filter_modality = nullptr;
    Gtk::Entry* m_entry_filter_studydescription = nullptr;
    Gtk::Entry* m_entry_filter_datefrom = nullptr;
    Gtk::Entry* m_entry_filter_dateto = nullptr;
    Gtk::Button* m_button_echo = nullptr;
    Gtk::Button* m_button_filter_search = nullptr;
    Gtk::Button* m_button_filter_clear = nullptr;
    Gtk::Button* m_button_show_local = nullptr;
    Gtk::Button* m_button_remove_study = nullptr;
    Gtk::Button* m_button_toggle_sidebar = nullptr;
    Gtk::Box* m_sidebar = nullptr;
    Gtk::Paned* m_main_paned = nullptr;
    int m_saved_paned_position = 400;
    Gtk::ToggleButton* m_tool_navigate = nullptr;
    Gtk::ToggleButton* m_tool_windowlevel = nullptr;
    Gtk::ToggleButton* m_tool_valuepick = nullptr;
    Gtk::ToggleButton* m_tool_cursor = nullptr;
    Gtk::MenuButton* m_button_layout = nullptr;
    Gtk::Box* m_tiler_box = nullptr;
    Gtk::Box* m_viewer = nullptr;
    Gtk::Label* m_status_label = nullptr;
    Gtk::Spinner* m_busy_spinner = nullptr;

    // --- Actions ---
    Glib::RefPtr<Gio::SimpleActionGroup> m_win_actions;
    Glib::RefPtr<Gio::SimpleAction> m_action_fetch;
    Glib::RefPtr<Gio::SimpleAction> m_action_store;
    Glib::RefPtr<Gio::SimpleAction> m_action_window_level;
    bool m_updating_tool_buttons = false;

    // --- Study tree model ---
    /// Gtk::TreeStore mirroring `m_rows`: one payload index per visible row
    /// (study, series and image rows all live in the tree).
    Glib::RefPtr<Gtk::TreeStore> m_tree;
    Gtk::TreeView* m_tree_view = nullptr;
    /// Columns and cell renderers of the tree; owned here so their C objects
    /// outlive init_study_list().
    std::vector<std::unique_ptr<Gtk::TreeViewColumn>> m_tree_columns;
    std::vector<std::unique_ptr<Gtk::CellRenderer>> m_tree_renderers;
    std::vector<std::shared_ptr<RowData>> m_rows;
    bool m_showing_query_results = false;

    // --- Viewer state ---
    std::unique_ptr<Aeskulap::Tiler> m_tiler;
    std::unique_ptr<Aeskulap::SeriesView> m_series_view;
    std::shared_ptr<Aeskulap::Study> m_current_study;
    /// Index of the series currently displayed (-1 when none).
    int m_current_series_index = -1;
    /// Instances currently shown in the tiler (subset of the series when
    /// in single-view mode).
    std::vector<std::shared_ptr<Aeskulap::Instance>> m_visible_instances;
    Aeskulap::Display::Tool m_current_tool = Aeskulap::Display::Tool::Navigate;
    bool m_syncing_window_level = false;
    bool m_syncing_cursor = false;
    bool m_single_view = false;
    int m_saved_columns = 1;
    int m_saved_rows = 1;

    // --- Progress / dialogs ---
    std::unique_ptr<ProgressDialog> m_progress;

    // --- Async bookkeeping ---
    std::vector<Glib::RefPtr<Glib::Dispatcher>> m_active_dispatchers;
    /// Marshals Pool::studiesChanged (which may fire on a loader worker
    /// thread) onto the main loop. Created here (main thread) and only
    /// emit()ted from the signal handler, so no main-thread state is
    /// touched off-thread.
    Glib::RefPtr<Glib::Dispatcher> m_pool_dispatcher;
    std::vector<LoadHandle> m_load_threads;
    sigc::connection m_pool_changed_connection;
    sigc::connection m_settings_changed_connection;
};