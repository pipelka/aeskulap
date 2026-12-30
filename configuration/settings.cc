// SPDX-License-Identifier: GPL-2.0-or-later
// STUB (Phase 0): in-memory only, no persistence yet.
// Owned by the config/data agent: replace internals with Glib::KeyFile
// persistence at $XDG_CONFIG_HOME/aeskulap/settings.ini. Keep the public
// API in settings.hh frozen.

#include "configuration/settings.hh"

#include <cstdlib>
#include <utility>

namespace Aeskulap {

struct Settings::Impl {
    std::string path;
    std::string localAeTitle = "AESKULAP";
    unsigned int localPort = 6000;
    std::string encoding = "ISO_IR 100";
    std::vector<Server> servers;
    std::vector<WindowLevelPreset> presets;
};

Settings& Settings::instance()
{
    static Settings settings;
    return settings;
}

Settings::Settings()
    : d(new Impl)
{
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg != nullptr && *xdg != '\0') {
        base = xdg;
    } else {
        const char* home = std::getenv("HOME");
        base = (home != nullptr) ? std::string(home) + "/.config" : std::string(".");
    }
    d->path = base + "/aeskulap/settings.ini";
}

Settings::~Settings() = default;

void Settings::load()
{
    // STUB: no persistence yet.
}

void Settings::save()
{
    // STUB: no persistence yet.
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
