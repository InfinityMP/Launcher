#include "core/system/FileTree.h"

#include <algorithm>

#include "core/platform/Paths.h"

#if defined(_WIN32)
#include <cwctype>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace infinity::core::system {

namespace fs = std::filesystem;
namespace platform = core::platform;

namespace {

// A path's parts, without the empty one a trailing separator leaves; letter case folded on Windows.
std::vector<fs::path::string_type> Parts(const fs::path &p) {
    std::error_code ec;
    fs::path full = fs::absolute(p, ec);
    if (ec) full = p;
    std::vector<fs::path::string_type> parts;
    for (const fs::path &part : full.lexically_normal()) {
        fs::path::string_type s = part.native();
        if (s.empty()) continue;
#if defined(_WIN32)
        for (auto &c : s) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
#endif
        parts.push_back(std::move(s));
    }
    return parts;
}

// A file, an empty folder or a link: removed itself, also when it is read-only.
std::error_code RemoveOne(const fs::path &path) {
#if defined(_WIN32)
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return {static_cast<int>(GetLastError()), std::system_category()};
    if (attributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(path.c_str(), attributes & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    const BOOL gone = attributes & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str());
    return gone ? std::error_code() : std::error_code(static_cast<int>(GetLastError()), std::system_category());
#else
    std::error_code ec;
    fs::remove(path, ec);
    return ec;
#endif
}

// A folder whose names are about to change.
void MakeWritable(const fs::path &dir) {
#if !defined(_WIN32) // on Windows a folder's read-only mark does not guard what is in it
    std::error_code ec;
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::add, ec);
#else
    (void)dir;
#endif
}

std::vector<fs::path> Children(const fs::path &dir, std::error_code &ec) {
    std::vector<fs::path> children;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) children.push_back(it->path());
    return children;
}

} // namespace

bool PathWithin(const fs::path &path, const fs::path &folder) {
    if (path.empty() || folder.empty()) return false;
    const auto p = Parts(path), f = Parts(folder);
    return f.size() <= p.size() && std::equal(f.begin(), f.end(), p.begin());
}

bool SamePath(const fs::path &a, const fs::path &b) { return PathWithin(a, b) && PathWithin(b, a); }

bool IsLink(const fs::path &path) {
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(path, ec))) return true;
#if defined(_WIN32)
    const fs::path named = path.has_filename() ? path : path.parent_path(); // without a trailing separator
    WIN32_FIND_DATAW found;
    const HANDLE find = FindFirstFileW(named.c_str(), &found);
    if (find == INVALID_HANDLE_VALUE) return false;
    FindClose(find);
    return (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(found.dwReserved0);
#else
    return false;
#endif
}

void RemoveTree(const fs::path &path, const std::vector<fs::path> &keep, TreeFailures &failed) {
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (status.type() == fs::file_type::not_found) return;
    bool holds = false;
    for (const fs::path &k : keep) {
        if (PathWithin(path, k)) return; // kept whole
        holds = holds || PathWithin(k, path);
    }
    if (IsLink(path)) {
        if (holds) return;
    } else if (fs::is_directory(status)) {
        MakeWritable(path);
        const size_t before = failed.size();
        const std::vector<fs::path> children = Children(path, ec);
        if (ec) failed.emplace_back(path, ec);
        for (const fs::path &child : children) RemoveTree(child, holds ? keep : std::vector<fs::path>(), failed);
        if (holds || failed.size() != before) return;
    }
    if (ec = RemoveOne(path); ec) failed.emplace_back(path, ec);
}

bool MergeTree(const fs::path &from, const fs::path &to, const std::vector<fs::path> &keep, std::string *error) {
    auto fail = [&](const fs::path &at, const std::error_code &why) {
        if (error) *error = platform::ToUtf8(at) + ": " + why.message();
        return false;
    };
    std::error_code ec;
    fs::create_directories(to, ec);
    MakeWritable(from);
    MakeWritable(to);
    const std::vector<fs::path> children = Children(from, ec);
    if (ec) return fail(from, ec);
    for (const fs::path &child : children) {
        const fs::path target = to / child.filename();
        const bool folder = !IsLink(child) && fs::is_directory(child, ec);
        if (folder && fs::is_directory(target, ec)) { // also one the player keeps elsewhere, through a link
            if (!MergeTree(child, target, keep, error)) return false;
            continue;
        }
        const bool there = fs::symlink_status(target, ec).type() != fs::file_type::not_found;
        if (there && std::any_of(keep.begin(), keep.end(), [&](const fs::path &k) { return PathWithin(target, k) || PathWithin(k, target); }))
            continue;
        if (there && (folder || fs::is_directory(target, ec))) { // a file where a folder goes, or the other way round
            TreeFailures failed;
            RemoveTree(target, {}, failed);
            if (!failed.empty()) return fail(failed.front().first, failed.front().second);
        }
        fs::rename(child, target, ec);
        if (ec) return fail(target, ec);
    }
    return true;
}

} // namespace infinity::core::system
