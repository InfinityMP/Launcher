// Unpacking an archive safely, whatever its format (ArchiveReader.cpp reads them): where each entry may land.
#include "core/system/Archive.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace infinity::core::system {

namespace fs = std::filesystem;
namespace log = core::log;
namespace platform = core::platform;

namespace {

std::vector<std::string> Parts(std::string_view name) {
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = name.size();
        parts.emplace_back(name.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

std::string Lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

struct FileCloser {
    void operator()(std::FILE *f) const { std::fclose(f); }
};

std::FILE *OpenWrite(const fs::path &p) {
#if defined(_WIN32)
    return _wfopen(p.c_str(), L"wb");
#else
    return std::fopen(p.c_str(), "wb");
#endif
}

ExtractResult Failed(ArchiveFault fault, std::string error) {
    ExtractResult r;
    r.fault = fault;
    r.error = std::move(error);
    return r;
}

// A link of the archive, made once every file is there: nothing is ever written through it.
struct PendingLink {
    fs::path at;       // the link's path
    fs::path target;   // symbolic: as written in the archive; hard: the file it is (a path under dest)
    bool hard = false;
    std::string name;  // the entry's, for an error
};

// p is dest or under it, once every link on the way is followed.
bool Within(const fs::path &p, const fs::path &dest) {
    std::error_code ec, root_ec;
    const fs::path real = fs::weakly_canonical(p, ec), root = fs::weakly_canonical(dest, root_ec);
    if (ec || root_ec) return false;
    const fs::path rel = real.lexically_relative(root);
    return !rel.empty() && *rel.begin() != "..";
}

// Makes the links: a symbolic link where the system allows it (Windows mostly does not: a copy of what it points
// at, when that is there), a hard link as a hard link or a copy. Each one is checked once made.
ExtractResult MakeLinks(const std::vector<PendingLink> &links, const fs::path &dest) {
    for (const PendingLink &l : links) {
        std::error_code ec;
        fs::remove(l.at, ec);
        fs::create_directories(l.at.parent_path(), ec);
        if (l.hard) {
            fs::create_hard_link(l.target, l.at, ec);
            if (ec) fs::copy_file(l.target, l.at, fs::copy_options::overwrite_existing, ec);
            if (ec) return Failed(ArchiveFault::Disk, "cannot write " + platform::ToUtf8(l.at) + ": " + ec.message());
            continue;
        }
        fs::create_symlink(l.target, l.at, ec);
        if (ec) {
            const fs::path pointed = l.at.parent_path() / l.target;
            std::error_code copy_ec;
            if (fs::exists(pointed, copy_ec) && Within(pointed, dest))
                fs::copy(pointed, l.at, fs::copy_options::recursive | fs::copy_options::overwrite_existing, copy_ec);
            else
                log::Warning("archive: the link {} was not made ({})", l.name, ec.message());
            continue;
        }
        if (!Within(l.at, dest)) { // through another link, it leads outside
            fs::remove(l.at, ec);
            return Failed(ArchiveFault::Unsafe, "a link that leads outside: " + l.name);
        }
    }
    ExtractResult made;
    made.ok = true;
    return made;
}

} // namespace

fs::path SafeRelative(std::string name, const std::string &strip) {
    std::replace(name.begin(), name.end(), '\\', '/');
    if (!strip.empty()) {
        if (!name.starts_with(strip)) return {};
        name.erase(0, strip.size());
    }
    if (name.empty() || name.front() == '/' || name.find(':') != std::string::npos) return {};
    fs::path out;
    for (const std::string &part : Parts(name)) {
        if (part.empty() || part == ".") continue;
        if (part == ".." || part.back() == '.' || part.back() == ' ') return {};
        out /= platform::FromUtf8(part);
    }
    return out;
}

bool LinkStaysInside(std::string_view entry, std::string_view target) {
    if (target.empty() || target.front() == '/' || target.front() == '\\' || target.find(':') != std::string_view::npos) return false;
    std::vector<std::string> at; // the folders walked down from the top
    for (const std::string &part : Parts(entry))
        if (!part.empty() && part != ".") at.push_back(part);
    if (!at.empty()) at.pop_back(); // the link's own name: the target is read from its folder
    for (const std::string &part : Parts(target)) {
        if (part.empty() || part == ".") continue;
        if (part != "..") {
            at.push_back(part);
        } else {
            if (at.empty()) return false;
            at.pop_back();
        }
    }
    return true;
}

std::string CommonTopFolder(const std::vector<ArchiveEntry> &entries) {
    std::string top;
    for (const ArchiveEntry &e : entries) {
        std::string name = e.name;
        std::replace(name.begin(), name.end(), '\\', '/');
        const size_t slash = name.find('/');
        if (slash == std::string::npos) return {};
        const std::string first = name.substr(0, slash + 1);
        if (top.empty()) top = first;
        else if (first != top) return {};
    }
    return top;
}

CaseFoldedTree::Names &CaseFoldedTree::Listing(const fs::path &dir) {
    const std::string key = platform::ToUtf8(dir);
    if (const auto it = dirs_.find(key); it != dirs_.end()) return it->second;
    Names names;
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        names.emplace(Lower(platform::ToUtf8(it->path().filename())), it->path().filename());
    return dirs_.emplace(key, std::move(names)).first->second;
}

fs::path CaseFoldedTree::Resolve(const fs::path &relative) {
    fs::path at = root_;
    for (const fs::path &part : relative) {
        Names &names = Listing(at);
        const auto [it, added] = names.emplace(Lower(platform::ToUtf8(part)), part);
        at /= it->second;
    }
    return at;
}

std::optional<std::vector<ArchiveEntry>> ListArchive(const fs::path &archive, std::string *error, ArchiveFault *fault) {
    ArchiveFault why = ArchiveFault::None;
    std::unique_ptr<IArchiveReader> reader = OpenArchive(archive, &why, error);
    if (!reader) {
        if (fault) *fault = why;
        return std::nullopt;
    }
    std::vector<ArchiveEntry> entries;
    for (ArchiveEntry e; reader->Next(e);) entries.push_back(std::move(e));
    if (reader->Fault() != ArchiveFault::None) {
        if (fault) *fault = reader->Fault();
        if (error) *error = reader->Error();
        return std::nullopt;
    }
    return entries;
}

ExtractResult ExtractArchive(const fs::path &archive, const fs::path &dest, const std::string &strip_rule,
                             const std::function<void(uint64_t bytes)> &on_progress, const std::atomic<bool> &cancel,
                             const std::function<bool(const fs::path &file)> &keeps) {
    std::string strip = strip_rule;
    if (strip == "*/") {
        std::string error;
        ArchiveFault fault = ArchiveFault::None;
        const auto entries = ListArchive(archive, &error, &fault);
        if (!entries) return Failed(fault, error);
        strip = CommonTopFolder(*entries);
    }
    ArchiveFault open_fault = ArchiveFault::None;
    std::string open_error;
    const std::unique_ptr<IArchiveReader> reader = OpenArchive(archive, &open_fault, &open_error);
    if (!reader) return Failed(open_fault, open_error);

    ExtractResult result;
    std::error_code ec;
    fs::create_directories(dest, ec);
    CaseFoldedTree tree(dest);
    std::vector<PendingLink> links;
    for (ArchiveEntry e; reader->Next(e);) {
        if (cancel.load()) return Failed(ArchiveFault::Cancelled, "cancelled");
        if (!strip.empty() && (!e.name.starts_with(strip) || e.name == strip)) continue; // outside strip, or it
        const fs::path relative = SafeRelative(e.name, strip);
        if (relative.empty()) return Failed(ArchiveFault::Unsafe, "an unsafe entry: " + e.name);
        const fs::path target = tree.Resolve(relative);
        if (e.folder) {
            fs::create_directories(target, ec);
            continue;
        }
        if (keeps && fs::symlink_status(target, ec).type() != fs::file_type::not_found && keeps(target)) continue;
        if (e.link) {
            if (!LinkStaysInside(platform::ToUtf8(relative), e.target))
                return Failed(ArchiveFault::Unsafe, "a link that leads outside: " + e.name + " -> " + e.target);
            links.push_back({target, platform::FromUtf8(e.target), false, e.name});
            continue;
        }
        if (e.hard_link) {
            const fs::path to = SafeRelative(e.target, strip);
            if (to.empty()) return Failed(ArchiveFault::Unsafe, "a link that leads outside: " + e.name + " -> " + e.target);
            links.push_back({target, tree.Resolve(to), true, e.name});
            continue;
        }
        if (e.encrypted) return Failed(ArchiveFault::Encrypted, "the archive needs a password: " + e.name);
        fs::create_directories(target.parent_path(), ec);
        fs::path part = target;
        part += ".part";
        {
            std::unique_ptr<std::FILE, FileCloser> out(OpenWrite(part));
            if (!out) return Failed(ArchiveFault::Disk, "cannot write " + platform::ToUtf8(target));
            bool disk_full = false;
            const bool read = reader->Read([&](const void *data, size_t n) {
                if (cancel.load()) return false;
                if (std::fwrite(data, 1, n, out.get()) != n) {
                    disk_full = true;
                    return false;
                }
                result.bytes += n;
                if (on_progress) on_progress(result.bytes);
                return true;
            });
            if (read && std::fflush(out.get()) != 0) disk_full = true;
            if (!read || disk_full) {
                out.reset();
                fs::remove(part, ec);
                if (cancel.load()) return Failed(ArchiveFault::Cancelled, "cancelled");
                if (disk_full) return Failed(ArchiveFault::Disk, "cannot write " + platform::ToUtf8(target) + " (disk full?)");
                return Failed(reader->Fault(), "cannot unpack " + e.name + ": " + reader->Error());
            }
        }
        fs::rename(part, target, ec);
        if (ec) return Failed(ArchiveFault::Disk, "cannot write " + platform::ToUtf8(target) + ": " + ec.message());
#if !defined(_WIN32)
        if (e.mode & 0111) ::chmod(target.c_str(), 0755); // an executable stays one; nothing else of the mode is kept
#endif
        ++result.files;
    }
    if (reader->Fault() != ArchiveFault::None) return Failed(reader->Fault(), reader->Error());
    if (cancel.load()) return Failed(ArchiveFault::Cancelled, "cancelled");
    if (ExtractResult made = MakeLinks(links, dest); !made.ok) return made;
    result.ok = true;
    return result;
}

} // namespace infinity::core::system
