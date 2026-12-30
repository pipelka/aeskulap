// SPDX-License-Identifier: GPL-2.0-or-later
// Persistent application settings, backed by a Glib::KeyFile INI file at
// $XDG_CONFIG_HOME/aeskulap/settings.ini (fallback: ~/.config/aeskulap/
// settings.ini). Replaces the old GConf backend (aconfiguration-gconf.cpp);
// key semantics follow configuration/aconfiguration.h and src/aeskulap.schemas.
//
// THREAD SAFETY
// -------------
// Settings is a process-wide singleton meant for use from the UI thread
// only. It is NOT thread-safe -- no locking around load()/save()/mutations,
// and changed() fires on whatever thread mutates (the old GConf backend
// wasn't thread-safe either). Worker threads that need configuration must
// snapshot the values they use on the UI thread.
//
// ON-DISK FORMAT (v1)
// -------------------
// A flat Glib::KeyFile INI. Lists are encoded as a `count` key plus one
// numbered group per record ("server 1" .. "server N", 1-based). The loader
// is tolerant: unknown groups/keys are ignored, a parse error or a missing
// file keeps the defaults, and a gap in the numbering stops the list at the
// last complete record. Sample file:
//
//   # Aeskulap settings. Written by Aeskulap::Settings (Glib::KeyFile).
//   [local]
//   ae-title = AESKULAP          # local DICOM AE title
//   port = 6000                  # local DICOM TCP port
//   encoding = ISO_IR 100        # DICOM Specific Character Set
//
//   [servers]
//   count = 1
//
//   [server 1]
//   title = My PACS              # human-readable name
//   hostname = pacs.example.org
//   ae-title = PACS              # remote AE title
//   port = 104
//   group = hospital             # free-form server group label
//   lossy = false                # offer lossy JPEG transfer syntaxes
//   relational = false           # use relational queries
//
//   [presets]
//   count = 1
//
//   [preset 1]
//   name = CT Abdomen
//   modality = CT                # empty = default for all modalities
//   description = abdomen routine
//   center = 40                  # VOI window center
//   width = 350                  # VOI window width
//
//   [ui]
//   sidebar-collapsed = true     # left panel collapsed at startup
//   filmstrip-size = 192         # filmstrip thumbnail edge length (px)
//
// Empty top-level scalars fall back to the documented defaults (old GConf
// backend semantics: empty local_aet/characterset meant "use default").

#include "configuration/settings.hh"

#include <glib.h>
#include <glibmm/convert.h>
#include <glibmm/error.h>
#include <glibmm/fileutils.h>
#include <glibmm/keyfile.h>
#include <glibmm/refptr.h>
#include <glibmm/ustring.h>

#include <algorithm>
#include <string>
#include <utility>

namespace Aeskulap {

namespace {

// Documented defaults (old GConf schema src/aeskulap.schemas).
constexpr const char* kDefaultAeTitle = "AESKULAP";
constexpr unsigned int kDefaultLocalPort = 6000;
constexpr const char* kDefaultEncoding = "ISO_IR 100";
constexpr unsigned int kDefaultServerPort = 104;
constexpr int kDefaultFilmstripSize = 192;

// Default CT window/level presets seeded on first run, matching the old
// GConf backend's add_default_presets_ct() (aconfiguration.cpp; the values
// are by Dr. Grover Ronald Pardo Holzwarth, as credited there).
void seedDefaultPresets(std::vector<WindowLevelPreset>& presets)
{
    const struct {
        const char* name;
        double center;
        double width;
    } kCtDefaults[] = {
        {"Abdomen", 50, 250},
        {"Head", 50, 150},
        {"Lung", -550, 2000},
        {"Mediastinum", 50, 450},
        {"Spine", 40, 300},
        {"Vertebrae", 530, 2300},
    };
    for (const auto& p : kCtDefaults) {
        WindowLevelPreset preset;
        preset.name = p.name;
        preset.modality = "CT";
        preset.center = p.center;
        preset.width = p.width;
        presets.push_back(preset);
    }
}

// Tolerant readers: a missing/unparsable key yields the fallback instead of
// throwing, so one bad entry never breaks the whole file.
std::string read_string(const Glib::KeyFile& keyfile, const std::string& group,
                        const std::string& key, const std::string& fallback)
{
    try {
        if (keyfile.has_key(group, key))
            return keyfile.get_string(group, key);
    } catch (const Glib::Error&) {
        // Fall through to the default.
    }
    return fallback;
}

long read_int(const Glib::KeyFile& keyfile, const std::string& group,
              const std::string& key, long fallback)
{
    try {
        if (keyfile.has_key(group, key))
            return keyfile.get_integer(group, key);
    } catch (const Glib::Error&) {
        // Fall through to the default.
    }
    return fallback;
}

double read_double(const Glib::KeyFile& keyfile, const std::string& group,
                   const std::string& key, double fallback)
{
    try {
        if (keyfile.has_key(group, key))
            return keyfile.get_double(group, key);
    } catch (const Glib::Error&) {
        // Fall through to the default.
    }
    return fallback;
}

bool read_bool(const Glib::KeyFile& keyfile, const std::string& group,
               const std::string& key, bool fallback)
{
    try {
        if (keyfile.has_key(group, key))
            return keyfile.get_boolean(group, key);
    } catch (const Glib::Error&) {
        // Fall through to the default.
    }
    return fallback;
}

// mkdir -p for the directory part of an absolute path.
void ensure_parent_directory(const std::string& file_path)
{
    const std::string::size_type slash = file_path.find_last_of('/');
    if (slash == std::string::npos || slash == 0)
        return;
    const std::string dir = file_path.substr(0, slash);
    if (g_mkdir_with_parents(dir.c_str(), 0700) != 0) {
        g_warning("Aeskulap: cannot create configuration directory '%s'", dir.c_str());
    }
}

}  // namespace

struct Settings::Impl {
    std::string path;
    std::string localAeTitle = kDefaultAeTitle;
    unsigned int localPort = kDefaultLocalPort;
    std::string encoding = kDefaultEncoding;
    std::vector<Server> servers;
    std::vector<WindowLevelPreset> presets;
    bool sidebar_collapsed = true;
    int filmstrip_size = kDefaultFilmstripSize;
};

Settings& Settings::instance()
{
    static Settings settings;
    return settings;
}

Settings::Settings()
    : d(new Impl)
{
    // g_get_user_config_dir() honours $XDG_CONFIG_HOME and falls back to
    // ~/.config with the usual GLib edge-case handling. GLib filenames use
    // '/' as separator on all platforms.
    d->path = Glib::filename_to_utf8(g_get_user_config_dir()) + "/aeskulap/settings.ini";
}

Settings::~Settings() = default;

void Settings::load()
{
    // Reset to the documented defaults first; a missing file or missing keys
    // simply keep them. Does not emit changed() (startup-time operation).
    d->localAeTitle = kDefaultAeTitle;
    d->localPort = kDefaultLocalPort;
    d->encoding = kDefaultEncoding;
    d->servers.clear();
    d->presets.clear();
    d->sidebar_collapsed = true;
    d->filmstrip_size = kDefaultFilmstripSize;

    const std::string file = Glib::filename_from_utf8(d->path);
    if (!Glib::file_test(file, Glib::FileTest::EXISTS)) {
        // First run: seed the default CT presets, matching the old GConf
        // backend (aconfiguration-gconf.cpp seeded when the presets
        // directory did not exist yet). In memory only -- the first save()
        // persists them. An existing-but-unparsable file keeps the plain
        // defaults without seeding (tolerant-load semantics above).
        seedDefaultPresets(d->presets);
        return;
    }

    const Glib::RefPtr<Glib::KeyFile> keyfile = Glib::KeyFile::create();
    try {
        keyfile->load_from_file(file);
    } catch (const Glib::Error& e) {
        g_warning("Aeskulap: cannot read settings file '%s': %s", d->path.c_str(), e.what());
        return;
    }

    // --- Local DICOM entity ([local]) ---
    const std::string ae_title = read_string(*keyfile, "local", "ae-title", std::string());
    if (!ae_title.empty())
        d->localAeTitle = ae_title;

    const long port = read_int(*keyfile, "local", "port", 0);
    if (port > 0)
        d->localPort = static_cast<unsigned int>(port);

    const std::string encoding = read_string(*keyfile, "local", "encoding", std::string());
    if (!encoding.empty())
        d->encoding = encoding;

    // --- UI state ([ui]) ---
    d->sidebar_collapsed = read_bool(*keyfile, "ui", "sidebar-collapsed", true);
    d->filmstrip_size =
        std::clamp(static_cast<int>(read_int(*keyfile, "ui", "filmstrip-size",
                                                kDefaultFilmstripSize)),
                   Settings::kMinFilmstripThumbnailSize,
                   Settings::kMaxFilmstripThumbnailSize);

    // --- Servers ([servers] count + [server N]) ---
    const long server_count = read_int(*keyfile, "servers", "count", 0);
    for (long i = 1; i <= server_count; ++i) {
        const std::string group = "server " + std::to_string(i);
        if (!keyfile->has_group(group))
            break;  // Tolerate gaps in older/hand-edited files.
        Server server;
        server.title = read_string(*keyfile, group, "title", std::string());
        server.hostname = read_string(*keyfile, group, "hostname", std::string());
        server.aeTitle = read_string(*keyfile, group, "ae-title", std::string());
        const long server_port = read_int(*keyfile, group, "port", 0);
        server.port = (server_port > 0) ? static_cast<unsigned int>(server_port)
                                        : kDefaultServerPort;
        server.group = read_string(*keyfile, group, "group", std::string());
        server.lossy = read_bool(*keyfile, group, "lossy", false);
        server.relational = read_bool(*keyfile, group, "relational", false);
        d->servers.push_back(server);
    }

    // --- Window/level presets ([presets] count + [preset N]) ---
    const long preset_count = read_int(*keyfile, "presets", "count", 0);
    for (long i = 1; i <= preset_count; ++i) {
        const std::string group = "preset " + std::to_string(i);
        if (!keyfile->has_group(group))
            break;
        WindowLevelPreset preset;
        preset.name = read_string(*keyfile, group, "name", std::string());
        preset.modality = read_string(*keyfile, group, "modality", std::string());
        preset.description = read_string(*keyfile, group, "description", std::string());
        preset.center = read_double(*keyfile, group, "center", 0.0);
        preset.width = read_double(*keyfile, group, "width", 0.0);
        d->presets.push_back(preset);
    }
}

void Settings::save()
{
    ensure_parent_directory(d->path);

    const Glib::RefPtr<Glib::KeyFile> keyfile = Glib::KeyFile::create();
    keyfile->set_comment(
        "Aeskulap settings. Written by Aeskulap::Settings (Glib::KeyFile), format v1;\n"
        "see configuration/settings.cc for the documented layout.");

    keyfile->set_string("local", "ae-title", d->localAeTitle);
    keyfile->set_integer("local", "port", static_cast<long>(d->localPort));
    keyfile->set_string("local", "encoding", d->encoding);

    keyfile->set_integer("servers", "count", static_cast<long>(d->servers.size()));
    for (std::size_t i = 0; i < d->servers.size(); ++i) {
        const std::string group = "server " + std::to_string(i + 1);
        const Server& server = d->servers[i];
        keyfile->set_string(group, "title", server.title);
        keyfile->set_string(group, "hostname", server.hostname);
        keyfile->set_string(group, "ae-title", server.aeTitle);
        keyfile->set_integer(group, "port", static_cast<long>(server.port));
        keyfile->set_string(group, "group", server.group);
        keyfile->set_boolean(group, "lossy", server.lossy);
        keyfile->set_boolean(group, "relational", server.relational);
    }

    keyfile->set_boolean("ui", "sidebar-collapsed", d->sidebar_collapsed);
    keyfile->set_integer("ui", "filmstrip-size", d->filmstrip_size);

    keyfile->set_integer("presets", "count", static_cast<long>(d->presets.size()));
    for (std::size_t i = 0; i < d->presets.size(); ++i) {
        const std::string group = "preset " + std::to_string(i + 1);
        const WindowLevelPreset& preset = d->presets[i];
        keyfile->set_string(group, "name", preset.name);
        keyfile->set_string(group, "modality", preset.modality);
        keyfile->set_string(group, "description", preset.description);
        keyfile->set_double(group, "center", preset.center);
        keyfile->set_double(group, "width", preset.width);
    }

    try {
        keyfile->save_to_file(Glib::filename_from_utf8(d->path));
    } catch (const Glib::Error& e) {
        g_warning("Aeskulap: cannot save settings to '%s': %s",
                  d->path.c_str(), e.what());
    }
    // save() deliberately does not emit changed().
}

const std::string& Settings::path() const
{
    return d->path;
}

const std::string& Settings::localAeTitle() const
{
    return d->localAeTitle;
}

void Settings::setLocalAeTitle(std::string value)
{
    d->localAeTitle = std::move(value);
    changed.emit();
}

unsigned int Settings::localPort() const
{
    return d->localPort;
}

void Settings::setLocalPort(unsigned int value)
{
    d->localPort = value;
    changed.emit();
}

const std::string& Settings::encoding() const
{
    return d->encoding;
}

void Settings::setEncoding(std::string value)
{
    d->encoding = std::move(value);
    changed.emit();
}

// --- UI state ---

bool Settings::sidebarCollapsed() const
{
    return d->sidebar_collapsed;
}

void Settings::setSidebarCollapsed(bool collapsed)
{
    d->sidebar_collapsed = collapsed;
    changed.emit();
}

int Settings::filmstripThumbnailSize() const
{
    return d->filmstrip_size;
}

void Settings::setFilmstripThumbnailSize(int size)
{
    const int clamped =
        std::clamp(size, kMinFilmstripThumbnailSize, kMaxFilmstripThumbnailSize);
    if (clamped == d->filmstrip_size) {
        return;
    }
    d->filmstrip_size = clamped;
    changed.emit();
}

const std::vector<Server>& Settings::servers() const
{
    return d->servers;
}

void Settings::addServer(const Server& server)
{
    d->servers.push_back(server);
    changed.emit();
}

void Settings::updateServer(std::size_t index, const Server& server)
{
    if (index < d->servers.size()) {
        d->servers[index] = server;
        changed.emit();
    }
}

void Settings::removeServer(std::size_t index)
{
    if (index < d->servers.size()) {
        d->servers.erase(d->servers.begin() + static_cast<long>(index));
        changed.emit();
    }
}

const std::vector<WindowLevelPreset>& Settings::presets() const
{
    return d->presets;
}

void Settings::addPreset(const WindowLevelPreset& preset)
{
    d->presets.push_back(preset);
    changed.emit();
}

void Settings::updatePreset(std::size_t index, const WindowLevelPreset& preset)
{
    if (index < d->presets.size()) {
        d->presets[index] = preset;
        changed.emit();
    }
}

void Settings::removePreset(std::size_t index)
{
    if (index < d->presets.size()) {
        d->presets.erase(d->presets.begin() + static_cast<long>(index));
        changed.emit();
    }
}

bool Settings::findPreset(const std::string& modality, const std::string& description,
                          WindowLevelPreset& out) const
{
    // Exact description match first.
    for (const auto& preset : d->presets) {
        if (!description.empty() && preset.description == description) {
            out = preset;
            return true;
        }
    }
    // Then modality match.
    for (const auto& preset : d->presets) {
        if (!modality.empty() && preset.modality == modality) {
            out = preset;
            return true;
        }
    }
    // Then a generic default.
    for (const auto& preset : d->presets) {
        if (preset.modality.empty()) {
            out = preset;
            return true;
        }
    }
    return false;
}

}  // namespace Aeskulap