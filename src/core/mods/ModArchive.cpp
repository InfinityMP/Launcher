#include "core/mods/ModArchive.h"

#include <algorithm>
#include <cctype>

#include "core/platform/Paths.h"

namespace infinity::core::mods {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> Parts(std::string_view name) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find('/', start);
        if (end == std::string_view::npos) end = name.size();
        if (end > start) parts.emplace_back(name.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

// macOS' resource forks and dot folders are never a mod.
bool Skipped(const std::string &part) { return part.empty() || part.front() == '.' || part == "__MACOSX"; }

size_t Depth(const std::string &root) { return static_cast<size_t>(std::count(root.begin(), root.end(), '/')); }

} // namespace

bool SafeEntryName(std::string_view name) {
    if (name.empty() || name.front() == '/' || name.find(':') != std::string_view::npos) return false;
    for (const std::string &part : Parts(name)) {
        if (part == ".") continue;
        if (part == ".." || part.back() == '.' || part.back() == ' ') return false;
    }
    return true;
}

ArchiveLook LookAtArchive(const std::vector<system::ArchiveEntry> &entries, const std::vector<std::string> &markers) {
    ArchiveLook look;
    std::vector<std::string> wanted;
    for (const std::string &m : markers) wanted.push_back(Lower(m));
    for (const system::ArchiveEntry &e : entries) {
        const bool link_out = (e.link && !system::LinkStaysInside(e.name, e.target)) || (e.hard_link && !SafeEntryName(e.target));
        if (look.unsafe.empty() && (link_out || !SafeEntryName(e.name))) look.unsafe = e.name;
        if (look.locked.empty() && e.encrypted) look.locked = e.name;
        if (!e.folder) look.bytes += e.size, ++look.files;
        const std::vector<std::string> parts = Parts(e.name);
        std::string root;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (Skipped(parts[i])) break;
            // a marker is a folder or a file of that name: the folder it is in is a mod
            if (std::find(wanted.begin(), wanted.end(), Lower(parts[i])) != wanted.end()) {
                if (std::find(look.roots.begin(), look.roots.end(), root) == look.roots.end()) look.roots.push_back(root);
                break;
            }
            root += parts[i] + "/";
        }
    }
    // a mod's own folders may be named like a marker (romfs/ holding a plugin/): only the shallowest root counts
    std::sort(look.roots.begin(), look.roots.end(), [](const std::string &a, const std::string &b) {
        return Depth(a) != Depth(b) ? Depth(a) < Depth(b) : a < b;
    });
    std::vector<std::string> kept;
    for (const std::string &r : look.roots)
        if (std::none_of(kept.begin(), kept.end(), [&](const std::string &k) { return r.starts_with(k); })) kept.push_back(r);
    look.roots = std::move(kept);
    return look;
}

std::string CleanFolderName(std::string_view wanted) {
    static constexpr std::string_view kKept = " _-"; // as mkw-recomp's import.py keeps them
    std::string out;
    for (const char c : wanted) {
        const auto u = static_cast<unsigned char>(c);
        const bool ok = std::isalnum(u) || kKept.find(c) != std::string_view::npos;
        if (ok) out += c;
        else if (out.empty() || out.back() != '_') out += '_';
    }
    auto trim = [&] {
        while (!out.empty() && (out.front() == ' ' || out.front() == '.' || out.front() == '_')) out.erase(out.begin());
        while (!out.empty() && (out.back() == ' ' || out.back() == '.' || out.back() == '_')) out.pop_back();
    };
    trim();
    if (out.size() > 63) out.resize(63);
    trim();
    return out;
}

namespace {

// '*' any run of characters, '?' one; letter case aside.
bool Wild(std::string_view pattern, std::string_view s) {
    if (pattern.empty()) return s.empty();
    if (pattern.front() == '*') {
        for (size_t skip = 0; skip <= s.size(); ++skip)
            if (Wild(pattern.substr(1), s.substr(skip))) return true;
        return false;
    }
    return !s.empty() && (pattern.front() == '?' || std::tolower(static_cast<unsigned char>(pattern.front())) == std::tolower(static_cast<unsigned char>(s.front()))) &&
           Wild(pattern.substr(1), s.substr(1));
}

} // namespace

bool KeptByMod(const std::vector<std::string> &patterns, std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    const std::string name = path.substr(path.find_last_of('/') + 1);
    return std::any_of(patterns.begin(), patterns.end(), [&](std::string p) {
        std::replace(p.begin(), p.end(), '\\', '/');
        return Wild(p, p.find('/') != std::string::npos ? path : name);
    });
}

std::string RootName(const std::string &root, const std::filesystem::path &archive) {
    if (root.empty()) return core::platform::ToUtf8(archive.stem());
    const std::vector<std::string> parts = Parts(root);
    return parts.empty() ? core::platform::ToUtf8(archive.stem()) : parts.back();
}

} // namespace infinity::core::mods
