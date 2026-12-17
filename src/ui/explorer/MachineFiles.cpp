// The places are found as MKWMP's picker finds them (launcher/src/Mkwmp.Core/Files/FileBrowser.cs Places): the
// player's own folders, Steam's libraries (from libraryfolders.vdf), then the drives, cards and mounts; only what is
// there now.
#include "ui/explorer/MachineFiles.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/platform/Paths.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnetwk.h>
#endif

namespace infinity::ui {

namespace fs = std::filesystem;
using core::platform::FromUtf8;
using core::platform::ToUtf8;

namespace {

enum { kMaxEntries = 20000 };

bool IsDir(const std::string &path) {
    std::error_code ec;
    return !path.empty() && fs::is_directory(FromUtf8(path), ec);
}

std::string NoEndSep(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\') && !(p.size() == 3 && p[1] == ':')) p.pop_back();
    return p;
}

std::string UserFolder(SDL_Folder which) {
    const char *f = SDL_GetUserFolder(which);
    return f && *f ? NoEndSep(f) : "";
}

// The "path" values of a libraryfolders.vdf (their \\ undone).
std::vector<std::string> VdfPaths(const std::string &vdf) {
    std::vector<std::string> out;
    size_t at = 0;
    while ((at = vdf.find("\"path\"", at)) != std::string::npos && out.size() < 32) {
        at += 6;
        const size_t q = vdf.find('"', at);
        if (q == std::string::npos) break;
        std::string v;
        size_t i = q + 1;
        for (; i < vdf.size() && vdf[i] != '"'; ++i) {
            if (vdf[i] == '\\' && i + 1 < vdf.size()) ++i;
            v += vdf[i];
        }
        out.push_back(v);
        at = i;
    }
    return out;
}

std::vector<std::string> SteamLibraries(std::vector<std::string> installs) {
#if defined(_WIN32)
    for (const char *var : {"ProgramFiles(x86)", "ProgramFiles"})
        if (const fs::path pf = core::platform::EnvPath(var); !pf.empty()) installs.push_back(ToUtf8(pf / "Steam"));
#endif
    std::vector<std::string> out;
    for (const std::string &install : installs) {
        std::ifstream in(FromUtf8(install) / "steamapps" / "libraryfolders.vdf", std::ios::binary);
        std::ostringstream s;
        s << in.rdbuf();
        std::vector<std::string> libs = VdfPaths(s.str());
        if (libs.empty()) libs.push_back(install);
        for (const std::string &lib : libs) {
            const std::string common = ToUtf8(FromUtf8(lib) / "steamapps" / "common");
            if (!IsDir(common)) continue;
            bool seen = false;
            for (const std::string &o : out) seen = seen || PathUnder(o, common);
            if (!seen) out.push_back(common);
        }
    }
    return out;
}

long long FreeBytes(const std::string &path) {
    std::error_code ec;
    const auto s = fs::space(FromUtf8(path), ec);
    return ec ? -1 : static_cast<long long>(s.available);
}

// The drives (Windows) or the mounts a player keeps games on (Linux: /, the cards and drives under /media, /run/media
// and /mnt), with their free space.
void Volumes(std::vector<FsPlace> &out) {
#if defined(_WIN32)
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        const std::string root = std::string(1, static_cast<char>('A' + i)) + ":\\";
        const UINT type = GetDriveTypeA(root.c_str());
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_CDROM || type == DRIVE_UNKNOWN) continue;
        FsPlace p;
        p.kind = type == DRIVE_REMOVABLE ? PlaceKind::Removable : type == DRIVE_REMOTE ? PlaceKind::Network : PlaceKind::Drive;
        p.path = root;
        if (p.kind == PlaceKind::Network) { // the share it is (the session's table, not the server)
            wchar_t remote[1024] = {};
            DWORD size = 1024;
            const std::wstring local = FromUtf8(root.substr(0, 2)).wstring();
            if (WNetGetConnectionW(local.c_str(), remote, &size) == NO_ERROR) p.detail = ToUtf8(fs::path(remote));
        } else { // a server that is gone answers late: never asked
            char label[MAX_PATH + 1] = {};
            if (GetVolumeInformationA(root.c_str(), label, sizeof label, nullptr, nullptr, nullptr, nullptr, 0)) p.name = label;
            p.free = FreeBytes(root);
        }
        out.push_back(std::move(p));
    }
#else
    FsPlace root;
    root.kind = PlaceKind::Root, root.path = "/", root.free = FreeBytes("/");
    out.push_back(root);
    std::ifstream mounts("/proc/mounts");
    std::string device, point, type;
    std::string rest;
    while (mounts >> device >> point >> type && std::getline(mounts, rest)) {
        // \040 is a space in /proc/mounts
        for (size_t at; (at = point.find("\\040")) != std::string::npos;) point.replace(at, 4, " ");
        const bool media = point.starts_with("/media/") || point.starts_with("/run/media/") || point.starts_with("/mnt/");
        if (!media || type == "cifs" || type == "smb3") continue; // a network share: NetworkShares's
        FsPlace p;
        p.kind = point.starts_with("/mnt/") ? PlaceKind::Mount : PlaceKind::Removable;
        p.path = point;
        p.name = PathName(point);
        p.free = FreeBytes(point);
        out.push_back(std::move(p));
    }
#endif
}

long long Seconds(const fs::file_time_type &t) {
    // libc++ has no clock_cast yet: the two clocks' now, and the distance from it
    const auto sys = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(t - fs::file_time_type::clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(sys.time_since_epoch()).count();
}

} // namespace

std::vector<FsPlace> MachineFiles::Places() {
    std::vector<FsPlace> out;
    auto add = [&](PlaceKind kind, const std::string &path) {
        if (!IsDir(path)) return;
        for (const FsPlace &p : out)
            if (PathUnder(p.path, path) && PathUnder(path, p.path)) return;
        FsPlace p;
        p.kind = kind, p.path = path;
        out.push_back(std::move(p));
    };
    add(PlaceKind::Home, UserFolder(SDL_FOLDER_HOME));
    add(PlaceKind::Downloads, UserFolder(SDL_FOLDER_DOWNLOADS));
    add(PlaceKind::Desktop, UserFolder(SDL_FOLDER_DESKTOP));
    add(PlaceKind::Documents, UserFolder(SDL_FOLDER_DOCUMENTS));
    for (const std::string &lib : SteamLibraries(steam_roots_)) add(PlaceKind::Steam, lib);
    Volumes(out);
    for (FsPlace &p : shares_.Places()) out.push_back(std::move(p));
    return out;
}

ShareResult MachineFiles::OpenShare(const std::string &address, const std::string &user, const std::string &password) {
    return shares_.Open(address, user, password);
}

FsListing MachineFiles::List(const std::string &folder) {
    if (auto server = shares_.ListServer(folder)) return std::move(*server);
    FsListing l;
    l.path = folder;
    std::error_code ec;
    const fs::path dir = FromUtf8(folder);
    if (!fs::exists(dir, ec)) {
        l.problem = FsListing::Missing;
        return l;
    }
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        l.problem = ec == std::errc::permission_denied ? FsListing::Denied : FsListing::Unreadable;
        return l;
    }
    for (; it != fs::directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (l.entries.size() >= kMaxEntries) {
            l.truncated = true;
            break;
        }
        const fs::directory_entry &e = *it;
        FsEntry x;
        x.name = ToUtf8(e.path().filename());
        x.path = PathJoin(folder, x.name);
        std::error_code e2;
        x.link = e.is_symlink(e2);
        x.folder = e.is_directory(e2);
        x.hidden = !x.name.empty() && x.name[0] == '.';
#if defined(_WIN32)
        const DWORD attr = GetFileAttributesW(e.path().c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) x.hidden = true;
#endif
        if (!x.folder) {
            const auto size = e.file_size(e2);
            x.size = e2 ? -1 : static_cast<long long>(size);
        }
        const auto when = e.last_write_time(e2);
        if (!e2) x.mtime = Seconds(when);
        l.entries.push_back(std::move(x));
    }
    return l;
}

int MachineFiles::Kind(const std::string &path) {
    std::error_code ec;
    const fs::path p = FromUtf8(path);
    if (fs::is_directory(p, ec)) return 1;
    return fs::exists(p, ec) ? 0 : -1;
}

// Steam's Gaming Mode (gamescope's session) has no desktop and no file manager to show.
bool MachineFiles::CanOpenExternally() {
    const char *gs = SDL_getenv("GAMESCOPE_WAYLAND_DISPLAY");
    return !(gs && *gs);
}

void MachineFiles::OpenExternally(const std::string &folder) {
    std::string url = folder;
    for (char &c : url)
        if (c == '\\') c = '/';
    const std::string full = (url.starts_with('/') ? "file://" : "file:///") + url;
    SDL_OpenURL(full.c_str());
}

ExplorerText MakeExplorerText(const core::i18n::ITextCatalog &text) {
    ExplorerText t;
    auto set = [&](std::string &field, std::string_view key) {
        if (const auto v = text.Find(key)) field = std::string(*v);
    };
    set(t.up, "explorer.up");
    set(t.share, "explorer.share");
    set(t.share_title, "explorer.share_title");
    set(t.share_rule, "explorer.share_rule");
    set(t.share_connecting, "explorer.share_connecting");
    set(t.share_user, "explorer.share_user");
    set(t.share_password, "explorer.share_password");
    set(t.share_denied, "explorer.share_denied");
    set(t.share_failed, "explorer.share_failed");
    set(t.go, "explorer.go");
    set(t.path_title, "explorer.path_title");
    set(t.places, "explorer.places");
    set(t.name, "explorer.name");
    set(t.modified, "explorer.modified");
    set(t.size, "explorer.size");
    set(t.use_folder, "explorer.use_folder");
    set(t.open_system, "explorer.open_system");
    set(t.close, "explorer.close");
    set(t.empty, "explorer.empty");
    set(t.empty_folder, "explorer.empty_folder");
    set(t.empty_hidden, "explorer.empty_hidden");
    set(t.denied, "explorer.denied");
    set(t.missing, "explorer.missing");
    set(t.unreadable, "explorer.unreadable");
    set(t.not_found, "explorer.not_found");
    set(t.truncated, "explorer.truncated");
    set(t.folder_only, "explorer.folder_only");
    set(t.file_only, "explorer.file_only");
    set(t.home, "explorer.home");
    set(t.downloads, "explorer.downloads");
    set(t.desktop, "explorer.desktop");
    set(t.documents, "explorer.documents");
    set(t.steam, "explorer.steam");
    set(t.root, "explorer.root");
    set(t.computer, "explorer.computer");
    set(t.drive, "explorer.drive");
    set(t.removable, "explorer.removable");
    set(t.network, "explorer.network");
    set(t.free, "explorer.free");
    set(t.hint_places, "explorer.hint_places");
    set(t.hint_list, "explorer.hint_list");
    set(t.hint_all, "explorer.hint_all");
    set(t.hint_fewer, "explorer.hint_fewer");
    set(t.hint_use, "explorer.hint_use");
    set(t.hint_system, "explorer.hint_system");
    return t;
}

} // namespace infinity::ui
