#include "ui/explorer/NetworkShares.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

#include "core/platform/Paths.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <lm.h>
#include <winnetwk.h>
#ifndef STYPE_MASK
#define STYPE_MASK 0x000000FF // lmshare.h's, not in every SDK
#endif
#else
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <thread>
#endif

namespace infinity::ui {

namespace fs = std::filesystem;
using core::platform::FromUtf8;
using core::platform::ToUtf8;

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool Same(const std::string &a, const std::string &b) { return Lower(a) == Lower(b); }

// "a/b\c/" -> {"a", "b", "c"}
std::vector<std::string> Steps(const std::string &text) {
    std::vector<std::string> out;
    std::string at;
    for (const char c : text) {
        if (c == '/' || c == '\\') {
            if (!at.empty()) out.push_back(std::move(at));
            at.clear();
        } else {
            at += c;
        }
    }
    if (!at.empty()) out.push_back(std::move(at));
    return out;
}

// %20 and the like, in an smb:// address
std::string Unescape(const std::string &s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string Escape(const std::string &s) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '/' || c == '$') out += ch;
        else out += '%', out += hex[c >> 4], out += hex[c & 15];
    }
    return out;
}

FsPlace SharePlace(const std::string &path, const ShareAddress &a) {
    FsPlace p;
    p.kind = PlaceKind::Network, p.path = path, p.name = a.share, p.detail = a.server;
    return p;
}

#if defined(_WIN32)

std::wstring Wide(const std::string &s) { return FromUtf8(s).wstring(); }
std::string Narrow(const std::wstring &s) { return ToUtf8(fs::path(s)); }

std::string SystemWords(DWORD code) {
    wchar_t *text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    std::string out = text ? Narrow(text) : "error " + std::to_string(code);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == '.')) out.pop_back();
    return out;
}

bool LoginWanted(DWORD r) {
    return r == ERROR_ACCESS_DENIED || r == ERROR_LOGON_FAILURE || r == ERROR_INVALID_PASSWORD || r == ERROR_BAD_USERNAME ||
           r == ERROR_ACCOUNT_RESTRICTION || r == ERROR_LOGON_TYPE_NOT_GRANTED || r == ERROR_NO_SUCH_LOGON_SESSION || r == ERROR_NOT_AUTHENTICATED;
}

bool Unreachable(DWORD r) {
    return r == ERROR_BAD_NETPATH || r == ERROR_BAD_NET_NAME || r == ERROR_NO_NET_OR_BAD_PATH || r == ERROR_NETWORK_UNREACHABLE ||
           r == ERROR_HOST_UNREACHABLE || r == ERROR_NO_NETWORK;
}

// The shares this session is connected to without a drive letter (a mapped drive is a drive among the others).
void Connected(std::vector<FsPlace> &out) {
    HANDLE e = nullptr;
    if (WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, nullptr, &e) != NO_ERROR) return;
    std::vector<unsigned char> buffer(64 * 1024);
    for (;;) {
        DWORD count = static_cast<DWORD>(-1), size = static_cast<DWORD>(buffer.size());
        const DWORD r = WNetEnumResourceW(e, &count, buffer.data(), &size);
        if (r != NO_ERROR) break;
        const auto *res = reinterpret_cast<const NETRESOURCEW *>(buffer.data());
        for (DWORD i = 0; i < count; ++i) {
            if (!res[i].lpRemoteName || (res[i].lpLocalName && *res[i].lpLocalName)) continue;
            const std::string unc = Narrow(res[i].lpRemoteName);
            if (const auto a = ParseShareAddress(unc); a && !a->share.empty()) out.push_back(SharePlace(a->Unc(), *a));
        }
    }
    WNetCloseEnum(e);
}

bool Reachable(const std::string &unc) {
    std::error_code ec;
    return fs::is_directory(FromUtf8(unc), ec);
}

#else

// Runs a program (no shell), gives it `input` on its standard input, and gives back what it wrote and its exit code;
// -1 when it could not run or ran past the timeout.
struct Ran {
    int code = -1;
    std::string output;
};

Ran Run(const std::vector<std::string> &argv, const std::string &input, int timeout_seconds) {
    Ran out;
    int in[2], pipe_out[2];
    if (pipe(in) != 0) return out;
    if (pipe(pipe_out) != 0) {
        close(in[0]), close(in[1]);
        return out;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(in[0]), close(in[1]), close(pipe_out[0]), close(pipe_out[1]);
        return out;
    }
    if (pid == 0) {
        dup2(in[0], 0), dup2(pipe_out[1], 1), dup2(pipe_out[1], 2);
        close(in[0]), close(in[1]), close(pipe_out[0]), close(pipe_out[1]);
        setenv("LC_ALL", "C", 1); // its words in English, which are read below
        std::vector<char *> args;
        for (const std::string &a : argv) args.push_back(const_cast<char *>(a.c_str()));
        args.push_back(nullptr);
        execvp(args[0], args.data());
        _exit(127);
    }
    close(in[0]), close(pipe_out[1]);
    if (!input.empty()) {
        const ssize_t w = write(in[1], input.data(), input.size());
        (void)w;
    }
    close(in[1]);
    fcntl(pipe_out[0], F_SETFL, O_NONBLOCK);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_seconds);
    int status = 0;
    bool done = false;
    char buffer[4096];
    while (!done) {
        for (ssize_t n; (n = read(pipe_out[0], buffer, sizeof buffer)) > 0;) out.output.append(buffer, static_cast<size_t>(n));
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) done = true;
        else if (std::chrono::steady_clock::now() > until) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            close(pipe_out[0]);
            return out;
        } else std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    for (ssize_t n; (n = read(pipe_out[0], buffer, sizeof buffer)) > 0;) out.output.append(buffer, static_cast<size_t>(n));
    close(pipe_out[0]);
    out.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return out;
}

// GVfs's FUSE folder, where gio mount's shares are folders.
fs::path GvfsDir() {
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    return fs::path(runtime && *runtime ? runtime : "/run/user/" + std::to_string(getuid())) / "gvfs";
}

// "smb-share:domain=X,server=nas,share=games,user=me" -> nas, games
std::optional<ShareAddress> FromGvfsName(const std::string &name) {
    if (!name.starts_with("smb-share:")) return std::nullopt;
    ShareAddress a;
    for (const std::string &kv : [&] {
             std::vector<std::string> parts;
             std::string at;
             for (const char c : name.substr(10)) {
                 if (c == ',') parts.push_back(std::move(at)), at.clear();
                 else at += c;
             }
             parts.push_back(at);
             return parts;
         }()) {
        const size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = kv.substr(0, eq), value = Unescape(kv.substr(eq + 1));
        if (key == "server") a.server = value;
        else if (key == "share") a.share = value;
    }
    if (a.server.empty() || a.share.empty()) return std::nullopt;
    return a;
}

// Mounted shares: cifs / smb3 in /proc/mounts and GVfs's.
std::vector<std::pair<ShareAddress, std::string>> Mounted() {
    std::vector<std::pair<ShareAddress, std::string>> out;
    std::ifstream mounts("/proc/mounts");
    std::string device, point, type, rest;
    while (mounts >> device >> point >> type && std::getline(mounts, rest)) {
        if (type != "cifs" && type != "smb3") continue;
        for (size_t at; (at = point.find("\\040")) != std::string::npos;) point.replace(at, 4, " ");
        for (size_t at; (at = device.find("\\040")) != std::string::npos;) device.replace(at, 4, " ");
        if (const auto a = ParseShareAddress(device); a && !a->share.empty()) out.emplace_back(*a, point);
    }
    std::error_code ec;
    for (fs::directory_iterator it(GvfsDir(), ec), end; !ec && it != end; it.increment(ec))
        if (const auto a = FromGvfsName(it->path().filename().string())) out.emplace_back(*a, it->path().string());
    return out;
}

std::optional<std::string> MountedAt(const ShareAddress &a) {
    for (const auto &[m, point] : Mounted())
        if (Same(m.server, a.server) && Same(m.share, a.share)) return point;
    return std::nullopt;
}

// gio's words for a share that wants a login
bool AsksLogin(const std::string &words) {
    const std::string w = Lower(words);
    return w.find("password") != std::string::npos || w.find("permission denied") != std::string::npos || w.find("access denied") != std::string::npos ||
           w.find("logon failure") != std::string::npos || w.find("authentication") != std::string::npos;
}

std::string LastLine(std::string words) {
    while (!words.empty() && (words.back() == '\n' || words.back() == ' ')) words.pop_back();
    const size_t at = words.rfind('\n');
    return at == std::string::npos ? words : words.substr(at + 1);
}

#endif

} // namespace

std::string ShareAddress::Url() const {
    std::string url = "smb://" + server;
    if (!share.empty()) url += "/" + Escape(share);
    if (!rest.empty()) url += "/" + Escape(rest);
    return url;
}

std::string ShareAddress::Unc() const {
    std::string unc = "\\\\" + server;
    if (!share.empty()) unc += "\\" + share;
    if (!rest.empty()) {
        std::string r = rest;
        std::replace(r.begin(), r.end(), '/', '\\');
        unc += "\\" + r;
    }
    return unc;
}

std::optional<ShareAddress> ParseShareAddress(const std::string &text) {
    std::string t = text;
    while (!t.empty() && (t.front() == ' ' || t.front() == '"')) t.erase(t.begin());
    while (!t.empty() && (t.back() == ' ' || t.back() == '"')) t.pop_back();
    bool url = false;
    if (Lower(t.substr(0, 6)) == "smb://") t = t.substr(6), url = true;
    else if (t.size() > 2 && (t[0] == '\\' || t[0] == '/') && (t[1] == '\\' || t[1] == '/')) t = t.substr(2);
    else return std::nullopt;
    std::vector<std::string> steps = Steps(url ? Unescape(t) : t);
    if (steps.empty()) return std::nullopt;
    ShareAddress a;
    a.server = steps[0];
    if (const size_t at = a.server.rfind('@'); url && at != std::string::npos) a.server = a.server.substr(at + 1); // smb://user@nas
    if (a.server.empty() || !std::isalnum(static_cast<unsigned char>(a.server[0]))) return std::nullopt;
    if (steps.size() > 1) a.share = steps[1];
    for (size_t i = 2; i < steps.size(); ++i) a.rest += (a.rest.empty() ? "" : "/") + steps[i];
    return a;
}

NetworkShares::NetworkShares(fs::path remembered) : file_(std::move(remembered)) {}

std::vector<std::string> NetworkShares::Remembered() {
    std::lock_guard lock(mutex_);
    std::vector<std::string> out;
    std::ifstream in(file_);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

void NetworkShares::Remember(const ShareAddress &a) {
    if (a.share.empty() || file_.empty()) return;
    ShareAddress root = a;
    root.rest.clear();
    const std::string url = root.Url();
    std::vector<std::string> all = Remembered();
    for (const std::string &r : all)
        if (Same(r, url)) return;
    all.insert(all.begin(), url);
    if (all.size() > 12) all.resize(12);
    std::lock_guard lock(mutex_);
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    std::ofstream out(file_, std::ios::trunc);
    for (const std::string &r : all) out << r << '\n';
}

std::vector<FsPlace> NetworkShares::Places() {
    std::vector<FsPlace> out;
    std::vector<ShareAddress> open;
#if defined(_WIN32)
    Connected(out);
    for (const FsPlace &p : out)
        if (const auto a = ParseShareAddress(p.path)) open.push_back(*a);
#else
    for (const auto &[a, point] : Mounted()) {
        out.push_back(SharePlace(point, a));
        open.push_back(a);
    }
#endif
    for (const std::string &r : Remembered()) {
        const auto a = ParseShareAddress(r);
        if (!a || a->share.empty()) continue;
        const bool is_open = std::any_of(open.begin(), open.end(), [&](const ShareAddress &o) { return Same(o.server, a->server) && Same(o.share, a->share); });
        if (is_open) continue;
#if defined(_WIN32)
        out.push_back(SharePlace(a->Unc(), *a));
#else
        out.push_back(SharePlace(a->Url(), *a));
#endif
    }
    return out;
}

std::optional<FsListing> NetworkShares::ListServer(const std::string &path) {
    const auto a = ParseShareAddress(path);
    if (!a || !a->share.empty()) return std::nullopt;
    FsListing l;
    l.path = path;
#if defined(_WIN32)
    SHARE_INFO_1 *shares = nullptr;
    DWORD read = 0, total = 0;
    const NET_API_STATUS r = NetShareEnum(const_cast<wchar_t *>(Wide("\\\\" + a->server).c_str()), 1, reinterpret_cast<LPBYTE *>(&shares), MAX_PREFERRED_LENGTH, &read, &total, nullptr);
    if (r != NERR_Success && r != ERROR_MORE_DATA) {
        l.problem = LoginWanted(r) ? FsListing::Denied : Unreachable(r) ? FsListing::Missing : FsListing::Unreadable;
        return l;
    }
    for (DWORD i = 0; i < read; ++i) {
        if ((shares[i].shi1_type & STYPE_MASK) != STYPE_DISKTREE || (shares[i].shi1_type & STYPE_SPECIAL)) continue;
        FsEntry e;
        e.name = Narrow(shares[i].shi1_netname);
        e.path = "\\\\" + a->server + "\\" + e.name;
        e.folder = true;
        l.entries.push_back(std::move(e));
    }
    NetApiBufferFree(shares);
#else
    const Ran r = Run({"gio", "list", "smb://" + a->server + "/"}, "", 20);
    if (r.code != 0) {
        l.problem = AsksLogin(r.output) ? FsListing::Denied : FsListing::Missing;
        return l;
    }
    for (const std::string &line : [&] {
             std::vector<std::string> lines;
             std::string at;
             for (const char c : r.output) {
                 if (c == '\n') lines.push_back(std::move(at)), at.clear();
                 else at += c;
             }
             if (!at.empty()) lines.push_back(at);
             return lines;
         }()) {
        if (line.empty() || line.back() == '$') continue;
        FsEntry e;
        e.name = line;
        ShareAddress s = *a;
        s.share = line;
        e.path = s.Url();
        e.folder = true;
        l.entries.push_back(std::move(e));
    }
#endif
    return l;
}

ShareResult NetworkShares::Open(const std::string &address, const std::string &user, const std::string &password) {
    const auto a = ParseShareAddress(address);
    if (!a) return {ShareResult::NotFound, "", ""};
#if defined(_WIN32)
    const std::string folder = a->Unc();
    if (user.empty() && !a->share.empty() && Reachable(folder)) {
        Remember(*a);
        return {ShareResult::Ok, folder, ""};
    }
    // a server alone: its IPC$, which NetShareEnum then goes through
    ShareAddress root = *a;
    root.rest.clear();
    const std::wstring remote = Wide(a->share.empty() ? "\\\\" + a->server + "\\IPC$" : root.Unc());
    NETRESOURCEW nr{};
    nr.dwType = a->share.empty() ? RESOURCETYPE_ANY : RESOURCETYPE_DISK;
    nr.lpRemoteName = const_cast<wchar_t *>(remote.c_str());
    const std::wstring wuser = Wide(user), wpassword = Wide(password);
    const DWORD r = WNetAddConnection2W(&nr, user.empty() ? nullptr : wpassword.c_str(), user.empty() ? nullptr : wuser.c_str(), CONNECT_TEMPORARY);
    if (r == NO_ERROR || r == ERROR_SESSION_CREDENTIAL_CONFLICT || r == ERROR_ALREADY_ASSIGNED) {
        if (a->share.empty()) return {ShareResult::Ok, "\\\\" + a->server, ""};
        if (Reachable(folder)) {
            Remember(*a);
            return {ShareResult::Ok, folder, ""};
        }
        if (r == ERROR_SESSION_CREDENTIAL_CONFLICT) return {ShareResult::Failed, "", SystemWords(r)};
        return {Reachable(root.Unc()) ? ShareResult::NotFound : ShareResult::NeedsLogin, "", ""};
    }
    if (LoginWanted(r)) return {ShareResult::NeedsLogin, "", ""};
    if (Unreachable(r)) return {ShareResult::NotFound, "", ""};
    return {ShareResult::Failed, "", SystemWords(r)};
#else
    auto there = [&](const std::string &point) -> ShareResult {
        const fs::path folder = a->rest.empty() ? fs::path(point) : fs::path(point) / a->rest;
        std::error_code ec;
        if (!fs::is_directory(folder, ec)) return {ShareResult::NotFound, "", ""};
        Remember(*a);
        return {ShareResult::Ok, folder.string(), ""};
    };
    if (!a->share.empty())
        if (const auto point = MountedAt(*a); point && user.empty()) return there(*point);
    ShareAddress root = *a;
    root.rest.clear();
    std::string input;
    if (!user.empty()) { // gio mount asks: User, Domain, Password ("DOMAIN\user" splits)
        std::string name = user, domain;
        if (const size_t at = user.find_first_of("\\/"); at != std::string::npos) domain = user.substr(0, at), name = user.substr(at + 1);
        input = name + "\n" + domain + "\n" + password + "\n";
    }
    const Ran r = Run({"gio", "mount", root.Url()}, input, 45);
    const bool already = Lower(r.output).find("already mounted") != std::string::npos;
    if (r.code == 127 || (r.code < 0 && r.output.empty())) return {ShareResult::Failed, "", "gio (GVfs) is needed to open network shares"};
    if (r.code != 0 && !already) {
        if (AsksLogin(r.output)) return {ShareResult::NeedsLogin, "", ""};
        return {ShareResult::Failed, "", LastLine(r.output)};
    }
    if (a->share.empty()) return {ShareResult::Ok, root.Url(), ""};
    if (const auto point = MountedAt(*a)) return there(*point);
    return {ShareResult::Failed, "", "the share was mounted, but not under " + GvfsDir().string()};
#endif
}

} // namespace infinity::ui
