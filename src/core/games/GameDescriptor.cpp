#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

std::string_view PlatformName(Platform p) {
    switch (p) {
    case Platform::WindowsX64: return "windows-x64";
    case Platform::LinuxX64: return "linux-x64";
    case Platform::LinuxArm64: return "linux-arm64";
    }
    return "?";
}

std::optional<Platform> ParsePlatform(std::string_view name) {
    for (const Platform p : {Platform::WindowsX64, Platform::LinuxX64, Platform::LinuxArm64})
        if (PlatformName(p) == name) return p;
    return std::nullopt;
}

std::string ReleaseAsset::Url() const { return "https://github.com/" + repo + "/releases/download/" + tag + "/" + name; }

const Build *GameDescriptor::BuildFor(Platform p) const {
    for (const Build &b : builds)
        if (b.platform == p) return &b;
    return nullptr;
}

const SettingRow *SettingsSchema::Find(const std::string &key) const {
    for (const SettingsPage &page : pages)
        for (const SettingsSection &section : page.sections)
            for (const SettingRow &row : section.rows)
                if (row.key == key) return &row;
    return nullptr;
}

} // namespace infinity::core::games
