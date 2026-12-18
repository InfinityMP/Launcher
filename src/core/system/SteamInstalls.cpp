#include "core/system/SteamInstalls.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/platform/Paths.h"

namespace infinity::core::system {

namespace fs = std::filesystem;

namespace {

// The path with its links resolved; itself when it cannot be (it is checked to exist first). Windows keeps the path as
// written: its libraries are not reached through links, and a resolved one could come back as \\?\C:\...
fs::path Real(const fs::path &p) {
#if defined(_WIN32)
    return p.lexically_normal();
#else
    std::error_code ec;
    fs::path r = fs::canonical(p, ec);
    return ec ? p : r;
#endif
}

// Two names of one folder compare the same: Windows' either separator and letter case.
std::string Key(const fs::path &p) {
#if defined(_WIN32)
    const std::u8string u = p.lexically_normal().generic_u8string();
    std::string k(u.begin(), u.end());
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    while (k.size() > 3 && k.back() == '/') k.pop_back();
    return k;
#else
    return p.native();
#endif
}

bool Has(const std::vector<fs::path> &list, const fs::path &p) {
    return std::any_of(list.begin(), list.end(), [&](const fs::path &o) { return Key(o) == Key(p); });
}

bool SameKey(std::string_view text, size_t at, std::string_view key) {
    if (at + key.size() > text.size()) return false;
    for (size_t i = 0; i < key.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[at + i])) != key[i]) return false;
    return true;
}

// A quoted string starting at text[at] == '"': its value, \\ and \" undone; at moves past its closing quote.
std::string Quoted(std::string_view text, size_t &at) {
    std::string v;
    for (++at; at < text.size() && text[at] != '"'; ++at) {
        if (text[at] == '\\' && at + 1 < text.size()) ++at;
        v += text[at];
    }
    ++at;
    return v;
}

} // namespace

std::vector<fs::path> SteamRootCandidates(const fs::path &home) {
    if (home.empty()) return {};
    const fs::path flatpak = home / ".var/app/com.valvesoftware.Steam";
    return {home / ".local/share/Steam",    home / ".steam/steam",       home / ".steam/root",
            home / ".steam/debian-installation", flatpak / ".local/share/Steam", flatpak / "data/Steam",
            home / "snap/steam/common/.local/share/Steam"};
}

std::vector<fs::path> ExistingSteamRoots(const std::vector<fs::path> &candidates) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const fs::path &c : candidates) {
        if (!fs::is_directory(c / "steamapps", ec) && !fs::is_directory(c / "userdata", ec)) continue;
        const fs::path real = Real(c);
        if (!Has(out, real)) out.push_back(real);
    }
    return out;
}

std::vector<std::string> ParseLibraryFolders(std::string_view vdf) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < vdf.size() && out.size() < 64) {
        if (vdf[at] != '"') {
            ++at;
            continue;
        }
        const bool path_key = SameKey(vdf, at + 1, "path") && at + 5 < vdf.size() && vdf[at + 5] == '"';
        Quoted(vdf, at);
        if (!path_key) continue;
        while (at < vdf.size() && std::isspace(static_cast<unsigned char>(vdf[at]))) ++at;
        if (at < vdf.size() && vdf[at] == '"') {
            std::string value = Quoted(vdf, at);
            if (!value.empty()) out.push_back(std::move(value));
        }
    }
    return out;
}

std::vector<fs::path> SteamLibraries(const fs::path &root) {
    std::vector<fs::path> libs;
    std::error_code ec;
    if (root.empty()) return libs;
    std::ifstream in(root / "steamapps" / "libraryfolders.vdf", std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    std::vector<fs::path> listed{root};
    for (const std::string &p : ParseLibraryFolders(text.str())) listed.push_back(platform::FromUtf8(p));
    for (const fs::path &lib : listed) {
        if (!fs::is_directory(lib / "steamapps", ec)) continue;
        const fs::path real = Real(lib);
        if (!Has(libs, real)) libs.push_back(real);
    }
    return libs;
}

} // namespace infinity::core::system
