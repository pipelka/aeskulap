// SPDX-License-Identifier: GPL-2.0-or-later
// Aeskulap settings: persistent application configuration.
//
// Frozen interface (Phase 0). Backed by an INI file at
// $XDG_CONFIG_HOME/aeskulap/settings.ini (fallback: ~/.config/aeskulap/settings.ini)
// via Glib::KeyFile. Singleton; call load() once at startup, save() after
// mutations. Every mutation emits changed() so the UI can refresh.
//
// Replaces the old GConf backend (configuration/aconfiguration-gconf.cpp)
// and the aeskulap.schemas GConf schema; key semantics follow
// configuration/aconfiguration.h and src/aeskulap.schemas.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <sigc++/sigc++.h>

namespace Aeskulap {

/// A remote DICOM server (PACS) the user can query, fetch from, or push to.
/// Mirrors the old Configuration::ServerData fields.
struct Server {
    std::string title;       ///< Human-readable name (old: m_name)
    std::string hostname;    ///< Hostname or IP address
    std::string aeTitle;     ///< Remote AE title (old: m_aet)
    unsigned int port = 104; ///< DICOM port
    std::string group;       ///< Server group label (old: m_group)
    bool lossy = false;      ///< Offer lossy JPEG transfer syntaxes
    bool relational = false; ///< Use relational queries (old: m_relational)
};

/// A saved window/level preset. Mirrors the old Aeskulap::WindowLevel.
struct WindowLevelPreset {
    std::string name;
    std::string modality;    ///< e.g. "CT"; empty = default for all modalities
    std::string description; ///< Preset description (old match key)
    double center = 0;       ///< Window center (VOI)
    double width = 0;        ///< Window width
};

class Settings {
public:
    static Settings& instance();

    /// Load from disk. Missing file/keys fall back to defaults
    /// (local AE title "AESKULAP", port 6000, charset "ISO_IR 100").
    /// On first run (no settings file yet) the default CT window/level
    /// presets are seeded in memory, as the old GConf backend did; the
    /// first save() persists them.
    void load();

    /// Write to disk. Callers invoke this after mutations; changed() is
    /// emitted by the setters themselves, not by save().
    void save();

    /// Absolute path of the INI file (for display/debug).
    const std::string& path() const;

    // --- Local DICOM entity ---

    const std::string& localAeTitle() const;
    void setLocalAeTitle(std::string value);

    unsigned int localPort() const;
    void setLocalPort(unsigned int value);

    /// DICOM Specific Character Set (old schema default: "ISO_IR 100").
    const std::string& encoding() const;
    void setEncoding(std::string value);

    // --- Servers ---

    const std::vector<Server>& servers() const;
    void addServer(const Server& server);
    void updateServer(std::size_t index, const Server& server);
    void removeServer(std::size_t index);

    // --- Window/level presets ---

    const std::vector<WindowLevelPreset>& presets() const;
    void addPreset(const WindowLevelPreset& preset);
    void updatePreset(std::size_t index, const WindowLevelPreset& preset);
    void removePreset(std::size_t index);

    // --- UI state ---

    /// Whether the left panel (query filters + study list) is collapsed.
    /// Collapsed is the default; the choice persists in the [ui] group.
    bool sidebarCollapsed() const;
    void setSidebarCollapsed(bool collapsed);

    /// Edge length in px of the square filmstrip thumbnails ([ui] group,
    /// key filmstrip-size); clamped to [kMinFilmstripThumbnailSize,
    /// kMaxFilmstripThumbnailSize]. Default 192.
    int filmstripThumbnailSize() const;
    void setFilmstripThumbnailSize(int size);

    static constexpr int kMinFilmstripThumbnailSize = 64;
    static constexpr int kMaxFilmstripThumbnailSize = 512;

    /// Best preset for modality+description (old Configuration::get_windowlevel):
    /// exact description match first, then modality match, then first preset
    /// with empty modality. Returns false when nothing matches.
    bool findPreset(const std::string& modality, const std::string& description,
                    WindowLevelPreset& out) const;

    /// Emitted after any mutation (setters emit; save() does not).
    sigc::signal<void()> changed;

    Settings(const Settings&) = delete;
    Settings& operator=(const Settings&) = delete;

private:
    Settings();
    ~Settings();

    struct Impl;
    Impl* d;
};

}  // namespace Aeskulap
