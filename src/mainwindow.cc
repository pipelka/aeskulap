// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap main window — see mainwindow.hh.
//
// The window shell (headerbar + content) comes from
// data/ui/mainwindow.ui via GResource; the ApplicationWindow itself is
// attached to the Gtk::Application through its constructor.

#include "mainwindow.hh"

#include <glibmm/i18n.h>
#include <gtkmm/cellrendererpixbuf.h>
#include <gtkmm/cellrenderertext.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/paned.h>
#include <gtkmm/treeviewcolumn.h>

#include <algorithm>
#include <mutex>
#include <thread>

namespace {

constexpr const char* kResourcePrefix = "/org/aeskulap/Aeskulap/ui/";

/// Upper-case ASCII copy of `text` (for the DICOMDIR basename check).
std::string ascii_upper(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

/// Basename of a path (both '/' and '\\' separators).
std::string path_basename(const std::string& path)
{
    const auto pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

/// HHMMSS[.fraction] -> HH:MM:SS (passes anything else through).
Glib::ustring format_dicom_time(const Glib::ustring& time)
{
    if (time.size() >= 6 &&
        time.substr(0, 6).find_first_not_of("0123456789") == Glib::ustring::npos) {
        return time.substr(0, 2) + ":" + time.substr(2, 2) + ":" + time.substr(4, 2);
    }
    return time;
}

/// "YYYY-MM-DD HH:MM:SS" (empty parts dropped) of one instance's study date.
Glib::ustring instance_datetime(const Aeskulap::Instance& instance)
{
    const auto& info = instance.info();
    Glib::ustring result = format_dicom_date(info.studyDate);
    const auto time = format_dicom_time(info.studyTime);
    if (!time.empty()) {
        if (!result.empty())
            result += " ";
        result += time;
    }
    return result;
}

/// Columns of the study browser tree (see MainWindow::rebuild_tree()).
struct StudyTreeColumns : Gtk::TreeModelColumnRecord {
    Gtk::TreeModelColumn<Glib::ustring> icon;
    Gtk::TreeModelColumn<Glib::ustring> patient;
    Gtk::TreeModelColumn<Glib::ustring> birth;
    Gtk::TreeModelColumn<Glib::ustring> description;
    Gtk::TreeModelColumn<Glib::ustring> modality;
    Gtk::TreeModelColumn<Glib::ustring> datetime;
    Gtk::TreeModelColumn<Glib::ustring> station;
    Gtk::TreeModelColumn<Glib::ustring> server;
    Gtk::TreeModelColumn<int> payload;  ///< index into MainWindow::m_rows

    StudyTreeColumns()
    {
        add(icon);
        add(patient);
        add(birth);
        add(description);
        add(modality);
        add(datetime);
        add(station);
        add(server);
        add(payload);
    }
};

const StudyTreeColumns& study_columns()
{
    static StudyTreeColumns columns;
    return columns;
}

}  // namespace

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

MainWindow::MainWindow(const Glib::RefPtr<Gtk::Application>& application)
    : Gtk::ApplicationWindow(application),
      m_app(application)
{
    set_default_size(1100, 760);
    set_title("Aeskulap");
    set_icon_name("aeskulap");

    m_builder = Gtk::Builder::create_from_resource(
        Glib::ustring(kResourcePrefix) + "mainwindow.ui");

    if (auto* headerbar = m_builder->get_widget<Gtk::HeaderBar>("headerbar"))
        set_titlebar(*headerbar);
    if (auto* content = m_builder->get_widget<Gtk::Box>("content"))
        set_child(*content);

    // --- Widgets owned by the Builder ---
    m_menu_button = m_builder->get_widget<Gtk::MenuButton>("menu_button");
    m_button_toggle_sidebar =
        m_builder->get_widget<Gtk::Button>("button_toggle_sidebar");
    m_sidebar = m_builder->get_widget<Gtk::Box>("sidebar");
    m_main_paned = m_builder->get_widget<Gtk::Paned>("main_paned");
    m_combo_server = m_builder->get_widget<Gtk::ComboBoxText>("combo_server");
    m_combo_series = m_builder->get_widget<Gtk::ComboBoxText>("combo_series");
    m_entry_filter_name = m_builder->get_widget<Gtk::Entry>("entry_filter_name");
    m_entry_filter_patientid = m_builder->get_widget<Gtk::Entry>("entry_filter_patientid");
    m_entry_filter_accessionnumber =
        m_builder->get_widget<Gtk::Entry>("entry_filter_accessionnumber");
    m_entry_filter_modality = m_builder->get_widget<Gtk::Entry>("entry_filter_modality");
    m_entry_filter_studydescription =
        m_builder->get_widget<Gtk::Entry>("entry_filter_studydescription");
    m_entry_filter_datefrom = m_builder->get_widget<Gtk::Entry>("entry_filter_datefrom");
    m_entry_filter_dateto = m_builder->get_widget<Gtk::Entry>("entry_filter_dateto");
    m_button_echo = m_builder->get_widget<Gtk::Button>("button_echo");
    m_button_filter_search = m_builder->get_widget<Gtk::Button>("button_filter_search");
    m_button_filter_clear = m_builder->get_widget<Gtk::Button>("button_filter_clear");
    m_button_show_local = m_builder->get_widget<Gtk::Button>("button_show_local");
    m_button_remove_study = m_builder->get_widget<Gtk::Button>("button_remove_study");
    m_tool_navigate = m_builder->get_widget<Gtk::ToggleButton>("tool_navigate");
    m_tool_windowlevel = m_builder->get_widget<Gtk::ToggleButton>("tool_windowlevel");
    m_tool_valuepick = m_builder->get_widget<Gtk::ToggleButton>("tool_valuepick");
    m_tool_cursor = m_builder->get_widget<Gtk::ToggleButton>("tool_cursor");
    m_button_layout = m_builder->get_widget<Gtk::MenuButton>("button_layout");
    m_tiler_box = m_builder->get_widget<Gtk::Box>("tiler_box");
    m_viewer = m_builder->get_widget<Gtk::Box>("viewer");
    m_status_label = m_builder->get_widget<Gtk::Label>("status_label");
    m_busy_spinner = m_builder->get_widget<Gtk::Spinner>("busy_spinner");

    m_progress = std::make_unique<ProgressDialog>(*this);

    init_actions();
    init_menu();
    init_study_list();
    init_viewer();
    connect_signals();

    refresh_server_combo();
    refresh_local_list();
    set_active_tool(Aeskulap::Display::Tool::Navigate);
    set_status(gettext("Ready"));

    // Left panel: collapsed by default; honour the persisted choice.
    if (m_sidebar != nullptr &&
        Aeskulap::Settings::instance().sidebarCollapsed()) {
        m_sidebar->set_visible(false);
        if (m_button_toggle_sidebar != nullptr)
            m_button_toggle_sidebar->set_tooltip_text(gettext("Show panel"));
    }
}

void MainWindow::open_files(const std::vector<std::string>& paths)
{
    std::vector<std::string> files;
    std::vector<std::string> dicomdirs;
    for (const auto& path : paths) {
        if (ascii_upper(path_basename(path)) == "DICOMDIR")
            dicomdirs.push_back(path);
        else
            files.push_back(path);
    }
    if (!files.empty())
        load_paths_async(files, false);
    if (!dicomdirs.empty())
        load_paths_async(dicomdirs, true);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void MainWindow::init_actions()
{
    // --- Window actions ("win." prefix) ---
    m_win_actions = Gio::SimpleActionGroup::create();
    m_win_actions->add_action("open-file", [this]() { on_open_file(); });
    m_win_actions->add_action("open-dicomdir", [this]() { on_open_dicomdir(); });
    m_win_actions->add_action("fullscreen", [this]() { on_fullscreen(); });
    for (const char* name : {"layout-auto", "layout-1x1", "layout-2x2",
                             "layout-3x3", "layout-2x3", "layout-3x2"}) {
        const Glib::ustring action_name(name);
        m_win_actions->add_action(action_name, [this, action_name]() {
            on_layout_action(action_name);
        });
    }
    m_action_fetch = m_win_actions->add_action("fetch", [this]() { on_fetch(); });
    m_action_store = m_win_actions->add_action("store", [this]() { on_store(); });
    m_action_window_level =
        m_win_actions->add_action("window-level", [this]() { on_window_level(); });

    insert_action_group("win", m_win_actions);

    // --- Application actions ("app." prefix) ---
    m_app->add_action("about", [this]() { show_about_dialog(*this); });
    m_app->add_action("preferences", [this]() { on_settings(); });
    m_app->add_action("quit", [this]() { close(); });

    update_action_states();
}

void MainWindow::init_menu()
{
    auto menu = Gio::Menu::create();

    auto file_section = Gio::Menu::create();
    file_section->append(gettext("Open DICOM File…"), "win.open-file");
    file_section->append(gettext("Open DICOMDIR…"), "win.open-dicomdir");
    menu->append_section(file_section);

    auto view_section = Gio::Menu::create();
    view_section->append(gettext("Fullscreen"), "win.fullscreen");
    menu->append_section(view_section);

    auto settings_section = Gio::Menu::create();
    settings_section->append(gettext("Preferences"), "app.preferences");
    menu->append_section(settings_section);

    auto help_section = Gio::Menu::create();
    help_section->append(gettext("About Aeskulap"), "app.about");
    help_section->append(gettext("Quit"), "app.quit");
    menu->append_section(help_section);

    if (m_menu_button != nullptr)
        m_menu_button->set_menu_model(menu);

    // Layout submenu of the tiler toolbar button.
    auto layout_menu = Gio::Menu::create();
    layout_menu->append(gettext("Automatic"), "win.layout-auto");
    layout_menu->append(gettext("1 × 1"), "win.layout-1x1");
    layout_menu->append(gettext("2 × 2"), "win.layout-2x2");
    layout_menu->append(gettext("3 × 3"), "win.layout-3x3");
    layout_menu->append(gettext("2 × 3"), "win.layout-2x3");
    layout_menu->append(gettext("3 × 2"), "win.layout-3x2");
    if (m_button_layout != nullptr)
        m_button_layout->set_menu_model(layout_menu);

    m_app->set_accels_for_action("app.quit", {"<Ctrl>q"});
    m_app->set_accels_for_action("app.preferences", {"<Ctrl>p"});
    m_app->set_accels_for_action("win.open-file", {"<Ctrl>o"});
    m_app->set_accels_for_action("win.fullscreen", {"F11"});
}

void MainWindow::init_study_list()
{
    const auto& cols = study_columns();
    m_tree = Gtk::TreeStore::create(cols);

    m_tree_view = m_builder->get_widget<Gtk::TreeView>("studytree");
    if (m_tree_view == nullptr)
        return;
    m_tree_view->set_model(m_tree);
    // Old browser (and the ColumnView it replaced) opened studies on a
    // single click; GTK4 defaults to double-click only.
    m_tree_view->set_activate_on_single_click(true);

    // Hierarchy icons (themed; blank when the icon theme lacks the name).
    // Columns and renderers are kept in members: their C objects must
    // outlive this function (stack wrappers would unref them).
    auto icon_renderer = std::make_unique<Gtk::CellRendererPixbuf>();
    auto icon_column = std::make_unique<Gtk::TreeViewColumn>();
    icon_column->pack_start(*icon_renderer, false);
    icon_column->add_attribute(icon_renderer->property_icon_name(), cols.icon);
    m_tree_renderers.push_back(std::move(icon_renderer));
    m_tree_columns.push_back(std::move(icon_column));
    m_tree_view->append_column(*m_tree_columns.back());

    // Old-browser column set: patient, birth date, description, modality,
    // date/time, station, server.
    auto add_text_column = [this](const char* title,
                                  const Gtk::TreeModelColumn<Glib::ustring>& column,
                                  bool expand) {
        auto renderer = std::make_unique<Gtk::CellRendererText>();
        auto text_column = std::make_unique<Gtk::TreeViewColumn>();
        text_column->pack_start(*renderer, expand);
        text_column->add_attribute(renderer->property_text(), column);
        text_column->set_title(gettext(title));
        m_tree_renderers.push_back(std::move(renderer));
        m_tree_columns.push_back(std::move(text_column));
        m_tree_view->append_column(*m_tree_columns.back());
    };
    add_text_column("Patient", cols.patient, true);
    add_text_column("Birth date", cols.birth, false);
    add_text_column("Description", cols.description, true);
    add_text_column("Modality", cols.modality, false);
    add_text_column("Date/time", cols.datetime, false);
    add_text_column("Station", cols.station, false);
    add_text_column("Server", cols.server, false);

    auto selection = m_tree_view->get_selection();
    if (selection) {
        selection->set_mode(Gtk::SelectionMode::BROWSE);
        selection->signal_changed().connect([this]() { on_tree_selection_changed(); });
    }
    m_tree_view->signal_row_activated().connect(
        [this](const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn* /*column*/) {
            on_tree_row_activated(path);
        });
}

void MainWindow::init_viewer()
{
    m_tiler = std::make_unique<Aeskulap::Tiler>();
    if (m_tiler_box != nullptr)
        m_tiler_box->append(*m_tiler);

    m_series_view = std::make_unique<Aeskulap::SeriesView>();
    if (m_series_view) {
        // Height follows the filmstrip content (one cell row); SeriesView
        // enforces its own minimum, so no size request is needed here.
        m_series_view->set_visible(false);
        // Same side margins as tiler_box (data/ui/mainwindow.ui) so the
        // strip lines up with the viewer above it.
        m_series_view->set_margin_start(6);
        m_series_view->set_margin_end(6);
    }
    if (m_viewer != nullptr && m_series_view)
        m_viewer->append(*m_series_view);
}

void MainWindow::connect_signals()
{
    if (m_button_echo != nullptr)
        m_button_echo->signal_clicked().connect([this]() { on_echo(); });
    if (m_button_filter_search != nullptr)
        m_button_filter_search->signal_clicked().connect([this]() { on_search(); });
    if (m_button_filter_clear != nullptr)
        m_button_filter_clear->signal_clicked().connect([this]() { on_clear_filters(); });
    if (m_button_show_local != nullptr)
        m_button_show_local->signal_clicked().connect([this]() { on_show_local(); });
    if (m_button_remove_study != nullptr)
        m_button_remove_study->signal_clicked().connect([this]() { on_remove_study(); });
    if (m_button_toggle_sidebar != nullptr)
        m_button_toggle_sidebar->signal_clicked().connect([this]() { on_toggle_sidebar(); });

    // Tool toggle buttons: mutually exclusive, the active one cannot be
    // toggled off.
    auto tool_toggle = [this](Gtk::ToggleButton* button, Aeskulap::Display::Tool tool) {
        if (button == nullptr)
            return;
        button->signal_toggled().connect([this, button, tool]() {
            if (m_updating_tool_buttons)
                return;
            if (button->get_active()) {
                set_active_tool(tool);
            } else {
                m_updating_tool_buttons = true;
                button->set_active(true);
                m_updating_tool_buttons = false;
            }
        });
    };
    tool_toggle(m_tool_navigate, Aeskulap::Display::Tool::Navigate);
    tool_toggle(m_tool_windowlevel, Aeskulap::Display::Tool::WindowLevel);
    tool_toggle(m_tool_valuepick, Aeskulap::Display::Tool::ValuePick);
    tool_toggle(m_tool_cursor, Aeskulap::Display::Tool::Cursor);

    if (m_combo_series != nullptr) {
        m_combo_series->signal_changed().connect([this]() {
            const int index = m_combo_series->get_active_row_number();
            if (index >= 0)
                show_series(index);
        });
    }

    if (m_series_view) {
        m_series_view->signalActiveChanged.connect([this](int index) {
            set_status(gettext("Image ") + std::to_string(index + 1));
        });
    }

    // Pool changes may originate from worker threads (Pool::loadFile runs
    // the loaders synchronously on the caller's thread). The dispatcher is
    // created here (main thread) and only emit()ted from the handler --
    // marshalling via make_dispatcher() inside the handler would touch
    // main-thread state (m_active_dispatchers) off-thread.
    m_pool_dispatcher = std::make_shared<Glib::Dispatcher>();
    m_pool_dispatcher->connect([this]() {
        if (!m_showing_query_results)
            refresh_local_list();
    });
    m_pool_changed_connection = Aeskulap::Pool::instance().studiesChanged.connect([this]() {
        m_pool_dispatcher->emit();
    });

    // Settings mutations happen on the main thread (dialogs), so a direct
    // refresh is safe.
    m_settings_changed_connection =
        Aeskulap::Settings::instance().changed.connect([this]() {
            refresh_server_combo();
            // The filmstrip size applies to the open strip immediately
            // (no-op while it is empty/hidden).
            if (m_series_view) {
                m_series_view->setCellSize(
                    Aeskulap::Settings::instance().filmstripThumbnailSize());
            }
        });
}

// ---------------------------------------------------------------------------
// Study list
// ---------------------------------------------------------------------------

void MainWindow::rebuild_tree(std::vector<std::shared_ptr<RowData>> studies)
{
    const auto& cols = study_columns();
    m_rows.clear();
    // TreeModel has no remove_all(): erase the roots one by one.
    for (auto iter = m_tree->children().begin(); iter != m_tree->children().end();)
        iter = m_tree->erase(iter);

    for (const auto& study_row : studies) {
        if (!study_row)
            continue;

        RowData study_payload = *study_row;
        study_payload.kind = RowData::Study;
        m_rows.push_back(std::make_shared<RowData>(study_payload));
        const int payload = static_cast<int>(m_rows.size()) - 1;

        auto iter = m_tree->append();
        Glib::ustring patient, birth, description, modality, datetime, server;
        if (study_row->is_query && study_row->query) {
            const auto& q = *study_row->query;
            patient = q.patientName;
            birth = format_dicom_date(q.patientBirthDate);
            description = q.studyDescription;
            modality = q.modalitiesInStudy;
            datetime = format_dicom_date(q.studyDate);
            const auto time = format_dicom_time(q.studyTime);
            if (!time.empty())
                datetime += (datetime.empty() ? Glib::ustring() : Glib::ustring(" ")) + time;
            server = q.server.title;
        } else if (study_row->study) {
            const auto& s = *study_row->study;
            patient = s.patientName;
            birth = format_dicom_date(s.patientBirthDate);
            description = s.studyDescription;
            modality = s.modalitiesInStudy;
            datetime = format_dicom_date(s.studyDate);
            const auto time = format_dicom_time(s.studyTime);
            if (!time.empty())
                datetime += (datetime.empty() ? Glib::ustring() : Glib::ustring(" ")) + time;
            server = s.serverTitle;
            if (modality.empty()) {
                // Locally loaded studies often lack (0008,0060); derive the
                // modality list from the series (DCOM-style '\' separation).
                std::vector<Glib::ustring> unique;
                for (const auto& series : s.series) {
                    const Glib::ustring m(series.modality);
                    if (!m.empty() &&
                        std::find(unique.begin(), unique.end(), m) == unique.end())
                        unique.push_back(m);
                }
                for (std::size_t i = 0; i < unique.size(); ++i)
                    modality += (i == 0 ? Glib::ustring() : Glib::ustring("\\")) + unique[i];
            }
        }
        (*iter)[cols.icon] = study_row->is_query ? Glib::ustring("folder-remote-symbolic")
                                                 : Glib::ustring("folder-symbolic");
        (*iter)[cols.patient] = patient;
        (*iter)[cols.birth] = birth;
        (*iter)[cols.description] = description;
        (*iter)[cols.modality] = modality;
        (*iter)[cols.datetime] = datetime;
        (*iter)[cols.station] = Glib::ustring();
        (*iter)[cols.server] = server;
        (*iter)[cols.payload] = payload;

        // Series and their images as children; C-FIND results carry no
        // hierarchy until they have been fetched.
        if (!study_row->study)
            continue;
        const auto& study = *study_row->study;
        for (std::size_t s = 0; s < study.series.size(); ++s) {
            const auto& series = study.series[s];
            RowData series_payload;
            series_payload.kind = RowData::Series;
            series_payload.study = study_row->study;
            series_payload.series_index = static_cast<int>(s);
            m_rows.push_back(std::make_shared<RowData>(series_payload));
            const int series_index = static_cast<int>(m_rows.size()) - 1;

            const auto& first = series.instances.empty()
                                    ? nullptr
                                    : series.instances.front().get();
            auto siter = m_tree->append(iter->children());
            (*siter)[cols.icon] = Glib::ustring("folder-symbolic");
            (*siter)[cols.patient] = Glib::ustring();
            (*siter)[cols.birth] = Glib::ustring();
            (*siter)[cols.description] = Glib::ustring(series.description);
            (*siter)[cols.modality] = Glib::ustring(series.modality);
            (*siter)[cols.datetime] = first ? instance_datetime(*first) : Glib::ustring();
            (*siter)[cols.station] =
                first ? Glib::ustring(first->info().stationName) : Glib::ustring();
            (*siter)[cols.server] = Glib::ustring();
            (*siter)[cols.payload] = series_index;

            for (std::size_t i = 0; i < series.instances.size(); ++i) {
                const auto& instance = series.instances[i];
                RowData image_payload;
                image_payload.kind = RowData::Image;
                image_payload.study = study_row->study;
                image_payload.series_index = static_cast<int>(s);
                image_payload.instance_index = static_cast<int>(i);
                m_rows.push_back(std::make_shared<RowData>(image_payload));
                const int image_index = static_cast<int>(m_rows.size()) - 1;

                const auto& info = instance->info();
                auto iiter = m_tree->append(siter->children());
                (*iiter)[cols.icon] = Glib::ustring("image-x-generic-symbolic");
                (*iiter)[cols.patient] = Glib::ustring();
                (*iiter)[cols.birth] = Glib::ustring();
                (*iiter)[cols.description] =
                    Glib::ustring("Image ") +
                    Glib::ustring::format(info.instanceNumber > 0
                                              ? info.instanceNumber
                                              : static_cast<int>(i) + 1);
                (*iiter)[cols.modality] = Glib::ustring(info.modality);
                (*iiter)[cols.datetime] = instance_datetime(*instance);
                (*iiter)[cols.station] = Glib::ustring(info.stationName);
                (*iiter)[cols.server] = Glib::ustring();
                (*iiter)[cols.payload] = image_index;
            }
        }
    }
    update_action_states();
}

void MainWindow::refresh_local_list()
{
    std::vector<std::shared_ptr<RowData>> rows;
    for (const auto& study : Aeskulap::Pool::instance().studies()) {
        auto row = std::make_shared<RowData>();
        row->is_query = false;
        row->study = study;
        rows.push_back(std::move(row));
    }
    m_showing_query_results = false;
    rebuild_tree(std::move(rows));
}

void MainWindow::fill_query_list(const std::vector<Aeskulap::QueryResult>& results)
{
    std::vector<std::shared_ptr<RowData>> rows;
    rows.reserve(results.size());
    for (const auto& query : results) {
        auto row = std::make_shared<RowData>();
        row->is_query = true;
        row->query = std::make_shared<Aeskulap::QueryResult>(query);
        rows.push_back(std::move(row));
    }
    m_showing_query_results = true;
    rebuild_tree(std::move(rows));
    set_status(gettext("Query results: ") + std::to_string(results.size()));
}

std::shared_ptr<MainWindow::RowData> MainWindow::row_at(
    const Gtk::TreeModel::iterator& iter) const
{
    if (!iter)
        return nullptr;
    const int payload = (*iter)[study_columns().payload];
    if (payload >= 0 && payload < static_cast<int>(m_rows.size()))
        return m_rows[static_cast<std::size_t>(payload)];
    return nullptr;
}

std::shared_ptr<MainWindow::RowData> MainWindow::selected_row() const
{
    if (m_tree_view == nullptr)
        return nullptr;
    const auto selection = m_tree_view->get_selection();
    if (!selection)
        return nullptr;
    return row_at(selection->get_selected());
}

void MainWindow::on_tree_row_activated(const Gtk::TreeModel::Path& path)
{
    if (m_tree == nullptr)
        return;
    auto iter = m_tree->get_iter(path);
    if (!iter)
        return;
    const auto row = row_at(iter);
    if (!row)
        return;

    switch (row->kind) {
    case RowData::Study:
        if (row->is_query)
            fetch_query_result(row->query);
        else if (row->study)
            open_study(row->study);
        break;
    case RowData::Series:
        if (row->study && row->series_index >= 0) {
            open_study(row->study);
            show_series(row->series_index);
        }
        break;
    case RowData::Image:
        if (row->study && row->series_index >= 0 && row->instance_index >= 0 &&
            row->series_index < static_cast<int>(row->study->series.size())) {
            const auto& series = row->study->series[static_cast<std::size_t>(row->series_index)];
            if (row->instance_index < static_cast<int>(series.instances.size())) {
                open_study(row->study);
                show_series(row->series_index);
                // Jump straight to the single clicked image: tiler shows it
                // alone, the filmstrip follows the selection.
                m_visible_instances = {series.instances[static_cast<std::size_t>(row->instance_index)]};
                m_single_view = true;
                populate_tiler();
                if (m_series_view)
                    m_series_view->setActiveIndex(row->instance_index);
            }
        }
        break;
    }
}

void MainWindow::on_tree_selection_changed()
{
    update_action_states();
}

void MainWindow::update_action_states()
{
    const auto row = selected_row();
    const bool has_query = row != nullptr && row->is_query;
    const bool has_local = row != nullptr && !row->is_query;

    if (m_action_fetch != nullptr)
        m_action_fetch->set_enabled(has_query);
    if (m_action_store != nullptr)
        m_action_store->set_enabled(has_local);
    if (m_action_window_level != nullptr)
        m_action_window_level->set_enabled(m_current_study != nullptr);
    if (m_button_remove_study != nullptr)
        m_button_remove_study->set_sensitive(has_local);
}

// ---------------------------------------------------------------------------
// Servers
// ---------------------------------------------------------------------------

void MainWindow::refresh_server_combo()
{
    if (m_combo_server == nullptr)
        return;
    m_combo_server->remove_all();
    for (const auto& server : Aeskulap::Settings::instance().servers()) {
        m_combo_server->append(
            Glib::ustring(server.title) + " (" + server.hostname + ":" +
            std::to_string(server.port) + ")");
    }
}

Aeskulap::Server MainWindow::selected_server() const
{
    Aeskulap::Server server;
    if (m_combo_server == nullptr)
        return server;
    const int row = m_combo_server->get_active_row_number();
    const auto& servers = Aeskulap::Settings::instance().servers();
    if (row < 0 || static_cast<std::size_t>(row) >= servers.size())
        return server;
    return servers[static_cast<std::size_t>(row)];
}

// ---------------------------------------------------------------------------
// Viewer
// ---------------------------------------------------------------------------

void MainWindow::open_study(const std::shared_ptr<Aeskulap::Study>& study)
{
    if (!study)
        return;
    m_current_study = study;
    m_current_series_index = -1;
    m_single_view = false;
    m_visible_instances.clear();

    if (m_combo_series != nullptr) {
        m_combo_series->remove_all();
        for (std::size_t i = 0; i < study->series.size(); ++i) {
            const auto& series = study->series[i];
            m_combo_series->append(
                std::to_string(i + 1) + ". " + series.modality + " — " +
                series.description + " (" +
                std::to_string(series.instances.size()) + ")");
        }
        if (!study->series.empty())
            m_combo_series->set_active(0);
    }

    set_status(Glib::ustring(study->patientName) + " — " +
               Glib::ustring(study->studyDescription));

    if (!study->series.empty())
        show_series(0);
    else
        populate_tiler();

    update_action_states();
}

void MainWindow::show_series(int index)
{
    if (!m_current_study || index < 0 ||
        index >= static_cast<int>(m_current_study->series.size()))
        return;

    m_current_series_index = index;
    m_single_view = false;
    const auto& series = m_current_study->series[static_cast<std::size_t>(index)];
    m_visible_instances = series.instances;

    // Filmstrip: SeriesView owns one Display per instance. The shared_ptr
    // aliases the series element inside the study (study outlives the view).
    if (m_series_view) {
        m_series_view->setCellSize(Aeskulap::Settings::instance().filmstripThumbnailSize());
        auto series_ptr = std::shared_ptr<Aeskulap::Series>(
            m_current_study, &m_current_study->series[static_cast<std::size_t>(index)]);
        m_series_view->setSeries(series_ptr);

        const auto window_level = preset_window_level(series);
        for (const auto& display : m_series_view->displays()) {
            if (!display)
                continue;
            display->setWindowLevel(window_level);
            display->setTool(m_current_tool);
            wire_display(*display);
        }
        m_series_view->set_visible(true);
    }

    populate_tiler();
    update_action_states();
}

void MainWindow::populate_tiler()
{
    if (!m_tiler)
        return;
    const int count = static_cast<int>(m_visible_instances.size());
    if (m_single_view)
        m_tiler->setLayout(1, 1);
    else
        m_tiler->autoLayout(std::max(1, std::min(count, 9)));
    fill_tiler();
}

void MainWindow::fill_tiler()
{
    if (!m_tiler)
        return;

    Aeskulap::WindowLevel window_level;
    if (m_current_study && m_current_series_index >= 0 &&
        m_current_series_index < static_cast<int>(m_current_study->series.size())) {
        window_level = preset_window_level(
            m_current_study->series[static_cast<std::size_t>(m_current_series_index)]);
    }

    const int count = static_cast<int>(m_visible_instances.size());
    for (int i = 0; i < m_tiler->displayCount(); ++i) {
        auto& display = m_tiler->display(i);
        if (i < count) {
            display.setInstance(m_visible_instances[static_cast<std::size_t>(i)]);
            display.setWindowLevel(window_level);
        } else {
            display.setInstance(nullptr);
        }
        display.setTool(m_current_tool);
        wire_display(display);
    }
}

void MainWindow::wire_display(Aeskulap::Display& display)
{
    // Window/level changes are synchronised across all displays.
    display.signalWindowLevelChanged.connect(
        [this, &display](double center, double width) {
            if (m_syncing_window_level)
                return;
            auto window_level = display.windowLevel();
            window_level.center = center;
            window_level.width = width;
            m_syncing_window_level = true;
            apply_window_level(window_level, &display);
            m_syncing_window_level = false;
            set_status(gettext("Window width ") +
                       std::to_string(static_cast<int>(width)) + gettext(", center ") +
                       std::to_string(static_cast<int>(center)));
        });

    display.signalValuePicked.connect([this](double nx, double ny, int value) {
        set_status(gettext("Value ") + std::to_string(value) + gettext(" at (") +
                   std::to_string(static_cast<int>(nx * 100)) + gettext("%, ") +
                   std::to_string(static_cast<int>(ny * 100)) + gettext("%)"));
    });

    // 3D-cursor synchronisation between displays.
    display.signalCursorMoved.connect([this, &display](double nx, double ny) {
        if (m_syncing_cursor)
            return;
        m_syncing_cursor = true;
        for (auto* other : all_displays()) {
            if (other != &display)
                other->setCursorOverlay(true, nx, ny);
        }
        m_syncing_cursor = false;
    });

    display.signalFrameChanged.connect([this, &display](int frame) {
        const auto instance = display.instance();
        if (instance)
            set_status(gettext("Frame ") + std::to_string(frame + 1) +
                       gettext(" of ") + std::to_string(instance->frameCount()));
    });

    // Double click toggles single-image view (old ADisplay behaviour).
    display.signalDoubleClicked.connect([this, &display]() {
        const auto instance = display.instance();
        if (!instance)
            return;
        if (!m_single_view) {
            if (m_tiler) {
                m_saved_columns = m_tiler->columns();
                m_saved_rows = m_tiler->rows();
            }
            m_single_view = true;
            m_visible_instances = {instance};
        } else {
            m_single_view = false;
            if (m_current_study && m_current_series_index >= 0 &&
                m_current_series_index <
                    static_cast<int>(m_current_study->series.size())) {
                m_visible_instances =
                    m_current_study->series[static_cast<std::size_t>(m_current_series_index)]
                        .instances;
            }
        }
        populate_tiler();
    });
}

std::vector<Aeskulap::Display*> MainWindow::all_displays()
{
    std::vector<Aeskulap::Display*> result;
    if (m_tiler) {
        for (int i = 0; i < m_tiler->displayCount(); ++i)
            result.push_back(&m_tiler->display(i));
    }
    if (m_series_view) {
        for (const auto& display : m_series_view->displays()) {
            if (display)
                result.push_back(display.get());
        }
    }
    return result;
}

Aeskulap::WindowLevel MainWindow::preset_window_level(const Aeskulap::Series& series) const
{
    Aeskulap::WindowLevel window_level;  // 0/0 = dataset default
    Aeskulap::WindowLevelPreset preset;
    if (Aeskulap::Settings::instance().findPreset(series.modality, series.description,
                                                  preset)) {
        window_level.center = preset.center;
        window_level.width = preset.width;
    }
    return window_level;
}

void MainWindow::apply_window_level(const Aeskulap::WindowLevel& window_level,
                                    Aeskulap::Display* skip)
{
    for (auto* display : all_displays()) {
        if (display != skip)
            display->setWindowLevel(window_level);
    }
}

void MainWindow::set_active_tool(Aeskulap::Display::Tool tool)
{
    m_current_tool = tool;
    for (auto* display : all_displays())
        display->setTool(tool);
    if (tool != Aeskulap::Display::Tool::Cursor) {
        for (auto* display : all_displays())
            display->setCursorOverlay(false, 0, 0);
    }
    update_tool_buttons();
}

void MainWindow::update_tool_buttons()
{
    m_updating_tool_buttons = true;
    if (m_tool_navigate != nullptr)
        m_tool_navigate->set_active(m_current_tool == Aeskulap::Display::Tool::Navigate);
    if (m_tool_windowlevel != nullptr)
        m_tool_windowlevel->set_active(
            m_current_tool == Aeskulap::Display::Tool::WindowLevel);
    if (m_tool_valuepick != nullptr)
        m_tool_valuepick->set_active(
            m_current_tool == Aeskulap::Display::Tool::ValuePick);
    if (m_tool_cursor != nullptr)
        m_tool_cursor->set_active(m_current_tool == Aeskulap::Display::Tool::Cursor);
    m_updating_tool_buttons = false;
}

void MainWindow::apply_layout(int columns, int rows)
{
    m_single_view = false;
    if (m_tiler != nullptr && columns > 0 && rows > 0) {
        m_tiler->setLayout(columns, rows);
        fill_tiler();
    }
}

void MainWindow::apply_auto_layout()
{
    populate_tiler();
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void MainWindow::on_open_file()
{
    auto paths = choose_dicom_files(*this, gettext("Open DICOM file"));
    if (!paths.empty())
        load_paths_async(paths, false);
}

void MainWindow::on_open_dicomdir()
{
    auto paths = choose_dicom_files(*this, gettext("Open DICOMDIR"));
    if (!paths.empty())
        load_paths_async(paths, true);
}

void MainWindow::on_search()
{
    const auto server = selected_server();
    if (server.hostname.empty()) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("Select a server first."));
        return;
    }

    Aeskulap::QueryParameters params;
    if (m_entry_filter_name != nullptr)
        params.patientName = m_entry_filter_name->get_text();
    if (m_entry_filter_patientid != nullptr)
        params.patientId = m_entry_filter_patientid->get_text();
    if (m_entry_filter_accessionnumber != nullptr)
        params.accessionNumber = m_entry_filter_accessionnumber->get_text();
    if (m_entry_filter_modality != nullptr)
        params.modality = m_entry_filter_modality->get_text();
    if (m_entry_filter_studydescription != nullptr)
        params.studyDescription = m_entry_filter_studydescription->get_text();
    if (m_entry_filter_datefrom != nullptr)
        params.studyDateFrom = m_entry_filter_datefrom->get_text();
    if (m_entry_filter_dateto != nullptr)
        params.studyDateTo = m_entry_filter_dateto->get_text();

    set_busy(true);
    set_status(gettext("Querying ") + Glib::ustring(server.title) + "…");

    struct Payload {
        std::vector<Aeskulap::QueryResult> results;
        std::string error;
    };
    auto payload = std::make_shared<Payload>();
    auto dispatcher = make_dispatcher([this, payload]() {
        set_busy(false);
        if (!payload->error.empty()) {
            set_status(gettext("Query failed"));
            show_message_dialog(this, Gtk::MessageType::ERROR,
                                gettext("Study query failed"), payload->error);
            return;
        }
        fill_query_list(payload->results);
    });

    Aeskulap::Network::instance().find(
        server, params,
        [payload, dispatcher](std::vector<Aeskulap::QueryResult> results,
                              std::string error) {
            payload->results = std::move(results);
            payload->error = std::move(error);
            dispatcher->emit();
        });
}

void MainWindow::on_clear_filters()
{
    for (Gtk::Entry* entry : {m_entry_filter_name, m_entry_filter_patientid,
                              m_entry_filter_accessionnumber, m_entry_filter_modality,
                              m_entry_filter_studydescription, m_entry_filter_datefrom,
                              m_entry_filter_dateto}) {
        if (entry != nullptr)
            entry->set_text({});
    }
}

void MainWindow::on_show_local()
{
    refresh_local_list();
    set_status(gettext("Showing local studies"));
}

void MainWindow::on_echo()
{
    const auto server = selected_server();
    if (server.hostname.empty()) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("Select a server first."));
        return;
    }

    set_busy(true);
    set_status(gettext("Testing connection…"));

    struct Payload {
        bool ok = false;
        std::string error;
    };
    auto payload = std::make_shared<Payload>();
    auto dispatcher = make_dispatcher([this, payload]() {
        set_busy(false);
        set_status(payload->ok ? gettext("C-ECHO successful")
                               : gettext("C-ECHO failed"));
        if (!payload->ok)
            show_message_dialog(this, Gtk::MessageType::ERROR,
                                gettext("C-ECHO failed"), payload->error);
    });

    // Network::echo() blocks; run it on a worker thread.
    std::thread([server, payload, dispatcher]() {
        std::string error;
        payload->ok = Aeskulap::Network::instance().echo(server, &error);
        payload->error = std::move(error);
        dispatcher->emit();
    }).detach();
}

void MainWindow::on_fetch()
{
    const auto row = selected_row();
    if (!row || !row->is_query) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("Select a query result to fetch first."));
        return;
    }
    fetch_query_result(row->query);
}

void MainWindow::fetch_query_result(const std::shared_ptr<Aeskulap::QueryResult>& query)
{
    if (!query)
        return;
    const auto server = query->server;
    if (server.hostname.empty()) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("This query result has no server information."));
        return;
    }

    set_busy(true);
    m_progress->begin(gettext("Fetching study…"));

    struct Payload {
        std::mutex mutex;
        int done = 0;
        int total = 0;
        std::string message;
        std::shared_ptr<Aeskulap::Study> study;
        std::string error;
        bool finished = false;
    };
    auto payload = std::make_shared<Payload>();

    // One dispatcher for the whole job: progress reports re-emit it, the
    // final callback sets `finished` and emits once more.
    auto dispatcher = std::make_shared<Glib::Dispatcher>();
    keep_dispatcher_alive(dispatcher);
    auto weak = std::weak_ptr<Glib::Dispatcher>(dispatcher);
    dispatcher->connect([this, payload, weak]() {
        std::lock_guard<std::mutex> lock(payload->mutex);
        if (!payload->finished) {
            m_progress->update(payload->done, payload->total, payload->message);
            return;
        }
        if (auto alive = weak.lock())
            release_dispatcher(alive);
        m_progress->end();
        set_busy(false);
        if (!payload->study) {
            set_status(gettext("Fetch failed"));
            show_message_dialog(this, Gtk::MessageType::ERROR,
                                gettext("Could not fetch study"), payload->error);
            return;
        }
        const auto study = payload->study;
        set_status(gettext("Study fetched."));
        // addStudy() emits studiesChanged, but the query-results view is
        // still active, so switch to the local list explicitly.
        Aeskulap::Pool::instance().addStudy(study);
        refresh_local_list();
        open_study(study);
    });

    Aeskulap::Network::instance().fetch(
        server, *query,
        [payload, dispatcher](int done, int total, const std::string& message) {
            std::lock_guard<std::mutex> lock(payload->mutex);
            payload->done = done;
            payload->total = total;
            payload->message = message;
            dispatcher->emit();
        },
        [payload, dispatcher](std::shared_ptr<Aeskulap::Study> study,
                              std::string error) {
            std::lock_guard<std::mutex> lock(payload->mutex);
            payload->study = std::move(study);
            payload->error = std::move(error);
            payload->finished = true;
            dispatcher->emit();
        });
}

void MainWindow::on_store()
{
    const auto row = selected_row();
    if (!row || row->is_query || !row->study) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("Select a local study to push first."));
        return;
    }
    const auto server = selected_server();
    if (server.hostname.empty()) {
        show_message_dialog(this, Gtk::MessageType::WARNING,
                            gettext("Select a server first."));
        return;
    }

    const auto study = row->study;
    set_busy(true);
    m_progress->begin(gettext("Pushing study…"));

    struct Payload {
        std::mutex mutex;
        int done = 0;
        int total = 0;
        std::string message;
        std::string error;
        bool finished = false;
    };
    auto payload = std::make_shared<Payload>();

    auto dispatcher = std::make_shared<Glib::Dispatcher>();
    keep_dispatcher_alive(dispatcher);
    auto weak = std::weak_ptr<Glib::Dispatcher>(dispatcher);
    dispatcher->connect([this, payload, weak]() {
        std::lock_guard<std::mutex> lock(payload->mutex);
        if (!payload->finished) {
            m_progress->update(payload->done, payload->total, payload->message);
            return;
        }
        if (auto alive = weak.lock())
            release_dispatcher(alive);
        m_progress->end();
        set_busy(false);
        if (!payload->error.empty()) {
            set_status(gettext("Push failed"));
            show_message_dialog(this, Gtk::MessageType::ERROR,
                                gettext("Could not push study"), payload->error);
            return;
        }
        set_status(gettext("Study pushed."));
    });

    Aeskulap::Network::instance().store(
        server, *study,
        [payload, dispatcher](int done, int total, const std::string& message) {
            std::lock_guard<std::mutex> lock(payload->mutex);
            payload->done = done;
            payload->total = total;
            payload->message = message;
            dispatcher->emit();
        },
        [payload, dispatcher](std::string error) {
            std::lock_guard<std::mutex> lock(payload->mutex);
            payload->error = std::move(error);
            payload->finished = true;
            dispatcher->emit();
        });
}

void MainWindow::on_remove_study()
{
    const auto row = selected_row();
    if (!row || row->is_query || !row->study)
        return;

    // Snapshot: the Pool may mutate concurrently from loader threads.
    const auto studies = Aeskulap::Pool::instance().studies();
    for (std::size_t i = 0; i < studies.size(); ++i) {
        if (studies[i] == row->study) {
            Aeskulap::Pool::instance().removeStudy(i);
            break;
        }
    }
    // studiesChanged triggers the list refresh.
}

void MainWindow::on_window_level()
{
    WindowLevelDialog dialog(*this);
    Aeskulap::WindowLevelPreset preset;
    if (!dialog.run(&preset))
        return;

    Aeskulap::WindowLevel window_level;
    window_level.center = preset.center;
    window_level.width = preset.width;
    m_syncing_window_level = true;
    for (auto* display : all_displays())
        display->setWindowLevel(window_level);
    m_syncing_window_level = false;

    set_status(gettext("Applied window/level preset “") + preset.name + gettext("”."));
}

void MainWindow::on_toggle_sidebar()
{
    if (m_sidebar == nullptr || m_main_paned == nullptr)
        return;

    if (m_sidebar->get_visible()) {
        // Remember the divider so re-showing restores the split.
        m_saved_paned_position = m_main_paned->get_position();
        m_sidebar->set_visible(false);
    } else {
        m_sidebar->set_visible(true);
        m_main_paned->set_position(m_saved_paned_position);
    }

    if (m_button_toggle_sidebar != nullptr)
        m_button_toggle_sidebar->set_tooltip_text(
            m_sidebar->get_visible() ? gettext("Hide panel")
                                     : gettext("Show panel"));

    Aeskulap::Settings::instance().setSidebarCollapsed(!m_sidebar->get_visible());
    Aeskulap::Settings::instance().save();
}

void MainWindow::on_settings()
{
    SettingsDialog dialog(*this);
    dialog.run();
    // Settings::changed already refreshed the server combo; re-read the
    // list in case servers/presets were edited.
    refresh_server_combo();
}

void MainWindow::on_fullscreen()
{
    if (is_fullscreen())
        unfullscreen();
    else
        fullscreen();
}

void MainWindow::on_layout_action(const Glib::ustring& name)
{
    if (name == "auto") {
        m_single_view = false;
        populate_tiler();
    } else if (name == "1x1") {
        apply_layout(1, 1);
    } else if (name == "2x2") {
        apply_layout(2, 2);
    } else if (name == "3x3") {
        apply_layout(3, 3);
    } else if (name == "2x3") {
        apply_layout(2, 3);
    } else if (name == "3x2") {
        apply_layout(3, 2);
    }
}

// ---------------------------------------------------------------------------
// Async loading
// ---------------------------------------------------------------------------

MainWindow::~MainWindow()
{
    // No loader thread may outlive the window (and with it the Pool state
    // and the dispatchers it emits on); join whatever is still running.
    // Loads only touch the Pool and emit dispatchers -- they never wait on
    // the main loop -- so joining here cannot deadlock.
    for (auto& handle : m_load_threads) {
        if (handle.thread.joinable())
            handle.thread.join();
    }
    m_load_threads.clear();
}

void MainWindow::reap_load_threads()
{
    for (auto it = m_load_threads.begin(); it != m_load_threads.end();) {
        if (it->done->load()) {
            if (it->thread.joinable())
                it->thread.join();
            it = m_load_threads.erase(it);
        } else {
            ++it;
        }
    }
}

void MainWindow::load_paths_async(std::vector<std::string> paths, bool dicomdir)
{
    set_busy(true);
    m_progress->begin(dicomdir ? gettext("Loading DICOMDIR…")
                               : gettext("Loading DICOM files…"));

    struct Payload {
        std::mutex mutex;
        int done = 0;
        int total = 0;
        std::string message;
        std::vector<std::string> errors;
        std::shared_ptr<Aeskulap::Study> last_study;
        bool finished = false;
    };
    auto payload = std::make_shared<Payload>();
    payload->total = static_cast<int>(paths.size());

    auto dispatcher = std::make_shared<Glib::Dispatcher>();
    keep_dispatcher_alive(dispatcher);
    auto weak = std::weak_ptr<Glib::Dispatcher>(dispatcher);
    dispatcher->connect([this, payload, weak]() {
        std::lock_guard<std::mutex> lock(payload->mutex);
        if (!payload->finished) {
            m_progress->update(payload->done, payload->total, payload->message);
            return;
        }
        if (auto alive = weak.lock())
            release_dispatcher(alive);
        m_progress->end();
        set_busy(false);

        if (!payload->errors.empty()) {
            Glib::ustring detail;
            for (const auto& error : payload->errors)
                detail += error + "\n";
            show_message_dialog(this, Gtk::MessageType::ERROR,
                                gettext("Loading failed for some files"), detail);
        }
        if (payload->last_study) {
            set_status(gettext("Loading complete."));
            // The pool signal may already have refreshed the list; make
            // sure we end up showing local studies and open the last one.
            refresh_local_list();
            open_study(payload->last_study);
        }
    });

    // Tracked (not detached) so ~MainWindow can join it: a loader thread
    // must not outlive the window or run against a destroyed Pool/UI.
    reap_load_threads();
    auto done = std::make_shared<std::atomic<bool>>(false);
    m_load_threads.push_back(LoadHandle{
        std::thread([paths, payload, dispatcher, dicomdir, done]() {
            auto& pool = Aeskulap::Pool::instance();
            auto report = [payload, dispatcher](int doneCount, int total,
                                                const std::string& message) {
                std::lock_guard<std::mutex> lock(payload->mutex);
                payload->done = doneCount;
                payload->total = total;
                payload->message = message;
                dispatcher->emit();
            };

            for (const auto& path : paths) {
                if (dicomdir) {
                    std::string error;
                    auto studies = pool.loadDicomDir(path, &error, report);
                    if (!studies.empty())
                        payload->last_study = studies.back();
                    if (!error.empty()) {
                        std::lock_guard<std::mutex> lock(payload->mutex);
                        payload->errors.push_back(error);
                    }
                } else {
                    auto study = pool.loadFile(path, report);
                    if (!study) {
                        std::lock_guard<std::mutex> lock(payload->mutex);
                        payload->errors.push_back(path);
                    } else {
                        payload->last_study = study;
                    }
                }
                std::lock_guard<std::mutex> lock(payload->mutex);
                ++payload->done;
            }

            payload->finished = true;
            dispatcher->emit();
            done->store(true);
        }),
        done});
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

void MainWindow::set_status(const Glib::ustring& text)
{
    if (m_status_label != nullptr)
        m_status_label->set_text(text);
}

void MainWindow::set_busy(bool busy)
{
    if (m_busy_spinner == nullptr)
        return;
    if (busy)
        m_busy_spinner->start();
    else
        m_busy_spinner->stop();
}

void MainWindow::keep_dispatcher_alive(const Glib::RefPtr<Glib::Dispatcher>& dispatcher)
{
    m_active_dispatchers.push_back(dispatcher);
}

void MainWindow::release_dispatcher(const Glib::RefPtr<Glib::Dispatcher>& dispatcher)
{
    auto& list = m_active_dispatchers;
    list.erase(std::remove(list.begin(), list.end(), dispatcher), list.end());
}

Glib::RefPtr<Glib::Dispatcher> MainWindow::make_dispatcher(
    std::function<void()> handler)
{
    auto dispatcher = std::make_shared<Glib::Dispatcher>();
    keep_dispatcher_alive(dispatcher);
    auto weak = std::weak_ptr<Glib::Dispatcher>(dispatcher);
    dispatcher->connect([this, weak, handler = std::move(handler)]() {
        handler();
        // One-shot: drop the keep-alive reference once the handler ran.
        if (auto alive = weak.lock())
            release_dispatcher(alive);
    });
    return dispatcher;
}