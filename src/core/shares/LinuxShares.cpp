// Linux's ways to a share, tried in order (ClientOrder): one already mounted (cifs / smb3 in /proc/mounts, GVfs's
// FUSE dir), KDE's kio-fuse (asked over D-Bus: SteamOS has it, without GVfs), GVfs (gio mount, when its smb backend is
// installed), then the built-in userspace client (libsmb2). The first three give a real folder; the last none.
#include "core/shares/ShareClient.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <system_error>
#include <thread>

#include "core/shares/Smb2Client.h"
#include "core/shares/ShareWords.h"

namespace infinity::core::shares {

namespace fs = std::filesystem;

namespace {

std::string Env(const char *name) {
    const char *v = std::getenv(name);
    return v ? v : "";
}

std::string RuntimeDir() {
    const std::string r = Env("XDG_RUNTIME_DIR");
    return r.empty() ? "/run/user/" + std::to_string(getuid()) : r;
}

// The session bus: the environment's, else the user's own socket (Steam's Game Mode may not pass it on).
std::string SessionBus() {
    const std::string a = Env("DBUS_SESSION_BUS_ADDRESS");
    return a.empty() ? "unix:path=" + RuntimeDir() + "/bus" : a;
}

bool OnPath(const std::string &name) {
    const std::string path = Env("PATH");
    for (size_t at = 0; at <= path.size();) {
        const size_t end = std::min(path.find(':', at), path.size());
        if (end > at && access((path.substr(at, end - at) + "/" + name).c_str(), X_OK) == 0) return true;
        at = end + 1;
    }
    return false;
}

bool IsDir(const fs::path &p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

// ---- a program run without a shell: what it wrote and its exit code; -1 when it could not run or ran too long
struct Ran {
    int code = -1;
    std::string output;
};

Ran Run(const std::vector<std::string> &argv, const std::string &input, int timeout_seconds, const std::vector<std::string> &env = {}) {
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
        setenv("LC_ALL", "C", 1); // its words in English, which are read
        for (const std::string &kv : env)
            if (const size_t eq = kv.find('='); eq != std::string::npos) setenv(kv.substr(0, eq).c_str(), kv.substr(eq + 1).c_str(), 1);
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
    char buffer[4096];
    for (bool done = false; !done;) {
        for (ssize_t n; (n = read(pipe_out[0], buffer, sizeof buffer)) > 0;) out.output.append(buffer, static_cast<size_t>(n));
        if (waitpid(pid, &status, WNOHANG) == pid) {
            done = true;
        } else if (std::chrono::steady_clock::now() > until) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            close(pipe_out[0]);
            out.output += "\ntimed out";
            return out;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    for (ssize_t n; (n = read(pipe_out[0], buffer, sizeof buffer)) > 0;) out.output.append(buffer, static_cast<size_t>(n));
    close(pipe_out[0]);
    out.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return out;
}

std::string LastLine(std::string words) {
    while (!words.empty() && (words.back() == '\n' || words.back() == ' ')) words.pop_back();
    const size_t at = words.rfind('\n');
    return at == std::string::npos ? words : words.substr(at + 1);
}

// ---- systemd's sd-bus, found at run time (no link dependency): a D-Bus call without a password on a command line
struct SdBusError {
    const char *name = nullptr, *message = nullptr;
    int need_free = 0;
};

class SdBus {
  public:
    static SdBus &Get() {
        static SdBus bus;
        return bus;
    }
    bool Ok() const { return ok_; }

    // One method call with one string in and one string out. The answer, or the error's name and words in *error.
    std::optional<std::string> CallString(const std::string &dest, const std::string &path, const std::string &iface, const std::string &member,
                                          const std::string &arg, int timeout_seconds, std::string *error) {
        void *bus = nullptr, *m = nullptr, *reply = nullptr;
        std::optional<std::string> out;
        SdBusError e;
        const std::string address = SessionBus();
        int r = new_(&bus);
        if (r >= 0) r = set_address_(bus, address.c_str());
        if (r >= 0) r = set_bus_client_(bus, 1);
        if (r >= 0) r = start_(bus);
        if (r >= 0) r = new_method_call_(bus, &m, dest.c_str(), path.c_str(), iface.c_str(), member.c_str());
        if (r >= 0) r = append_(m, "s", arg.c_str());
        if (r >= 0) r = call_(bus, m, static_cast<uint64_t>(timeout_seconds) * 1000000u, &e, &reply);
        if (r >= 0) {
            const char *s = nullptr;
            if (read_(reply, "s", &s) >= 0 && s) out = std::string(s);
        } else if (error) {
            *error = std::string(e.name ? e.name : "") + ": " + (e.message ? e.message : std::strerror(-r));
        }
        error_free_(&e);
        if (reply) message_unref_(reply);
        if (m) message_unref_(m);
        if (bus) close_unref_(bus);
        return out;
    }

  private:
    SdBus() {
        void *lib = dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return;
        auto sym = [lib](auto &field, const char *name) { field = reinterpret_cast<std::remove_reference_t<decltype(field)>>(dlsym(lib, name)); };
        sym(new_, "sd_bus_new");
        sym(set_address_, "sd_bus_set_address");
        sym(set_bus_client_, "sd_bus_set_bus_client");
        sym(start_, "sd_bus_start");
        sym(close_unref_, "sd_bus_flush_close_unref");
        sym(new_method_call_, "sd_bus_message_new_method_call");
        sym(append_, "sd_bus_message_append");
        sym(call_, "sd_bus_call");
        sym(read_, "sd_bus_message_read");
        sym(message_unref_, "sd_bus_message_unref");
        sym(error_free_, "sd_bus_error_free");
        ok_ = new_ && set_address_ && set_bus_client_ && start_ && close_unref_ && new_method_call_ && append_ && call_ && read_ && message_unref_ && error_free_;
    }

    bool ok_ = false;
    int (*new_)(void **) = nullptr;
    int (*set_address_)(void *, const char *) = nullptr;
    int (*set_bus_client_)(void *, int) = nullptr;
    int (*start_)(void *) = nullptr;
    void *(*close_unref_)(void *) = nullptr;
    int (*new_method_call_)(void *, void **, const char *, const char *, const char *, const char *) = nullptr;
    int (*append_)(void *, const char *, ...) = nullptr;
    int (*call_)(void *, void *, uint64_t, SdBusError *, void **) = nullptr;
    int (*read_)(void *, const char *, ...) = nullptr;
    void *(*message_unref_)(void *) = nullptr;
    void (*error_free_)(SdBusError *) = nullptr;
};

// ---- a share mounted already: cifs / smb3 (root's mount.cifs, fstab) or GVfs's
class MountedShares final : public IShareClient {
  public:
    std::string_view Name() const override { return "mounted"; }
    ShareOpened Open(const ShareAddress &a, const ShareLogin &) override {
        ShareOpened out;
        out.error = ShareError::Unavailable;
        if (a.share.empty()) return out;
        for (const auto &[m, point] : OpenSystemShares()) {
            if (!m.SameShare(a)) continue;
            const fs::path folder = a.folder.empty() ? fs::path(point) : fs::path(point) / a.folder;
            if (!IsDir(folder)) return {ShareError::NoShare, "", false, folder.string()};
            return {ShareError::None, folder.string(), false, ""};
        }
        return out;
    }
};

// ---- KDE's kio-fuse: mountUrl gives the URL's folder under its FUSE mount (/run/user/<uid>/kio-fuse-XXXXXX/smb/...).
// KIO has no password dialog here: the login goes in the URL.
class KioFuseShares final : public IShareClient {
  public:
    std::string_view Name() const override { return "kio-fuse"; }

    static bool Present() {
        std::vector<std::string> dirs;
        const std::string home = Env("XDG_DATA_HOME").empty() ? Env("HOME") + "/.local/share" : Env("XDG_DATA_HOME");
        dirs.push_back(home);
        std::string data = Env("XDG_DATA_DIRS");
        if (data.empty()) data = "/usr/local/share:/usr/share";
        for (size_t at = 0; at <= data.size();) {
            const size_t end = std::min(data.find(':', at), data.size());
            if (end > at) dirs.push_back(data.substr(at, end - at));
            at = end + 1;
        }
        dirs.push_back("/usr/share");
        for (const std::string &d : dirs) {
            std::error_code ec;
            if (fs::exists(fs::path(d) / "dbus-1" / "services" / "org.kde.KIOFuse.service", ec)) return true;
        }
        return false;
    }

    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override {
        ShareOpened out;
        out.error = ShareError::Unavailable;
        if (a.share.empty()) return out;
        std::string error;
        const std::optional<std::string> root = MountUrl(KioFuseUrl(a.Root(), login), !login.Guest(), &error);
        if (!root) {
            out.error = KioFuseError(error, login.Guest());
            out.detail = error;
            return out;
        }
        const fs::path folder = a.folder.empty() ? fs::path(*root) : fs::path(*root) / a.folder;
        if (!IsDir(*root)) return {login.Guest() ? ShareError::NeedsLogin : ShareError::Failed, "", false, *root};
        if (!IsDir(folder)) return {ShareError::NoShare, "", false, folder.string()};
        return {ShareError::None, folder.string(), false, ""};
    }

  private:
    static std::optional<std::string> MountUrl(const std::string &url, bool secret, std::string *error) {
        if (SdBus::Get().Ok())
            return SdBus::Get().CallString("org.kde.KIOFuse", "/org/kde/KIOFuse", "org.kde.KIOFuse.VFS", "mountUrl", url, 45, error);
        // no sd-bus: gdbus, but never with a password on its command line (other users can read those)
        if (secret || !OnPath("gdbus")) {
            *error = "org.freedesktop.DBus.Error.ServiceUnknown: no D-Bus client";
            return std::nullopt;
        }
        const Ran r = Run({"gdbus", "call", "--session", "--timeout", "45", "--dest", "org.kde.KIOFuse", "--object-path", "/org/kde/KIOFuse", "--method",
                           "org.kde.KIOFuse.VFS.mountUrl", url},
                          "", 50, {"DBUS_SESSION_BUS_ADDRESS=" + SessionBus()});
        const std::string path = r.code == 0 ? GdbusString(r.output) : "";
        if (path.empty()) {
            *error = LastLine(r.output);
            return std::nullopt;
        }
        return path;
    }
};

// ---- GVfs: gio mount (the desktop's way), when its smb backend is installed; the share is then under GVfs's dir
class GvfsShares final : public IShareClient {
  public:
    std::string_view Name() const override { return "gvfs"; }

    static bool Present() {
        if (!OnPath("gio")) return false;
        for (const char *p : {"/usr/libexec/gvfsd-smb", "/usr/lib/gvfs/gvfsd-smb", "/usr/libexec/gvfs/gvfsd-smb", "/usr/lib64/gvfs/gvfsd-smb",
                              "/usr/lib/x86_64-linux-gnu/gvfs/gvfsd-smb", "/usr/lib/aarch64-linux-gnu/gvfs/gvfsd-smb"})
            if (access(p, X_OK) == 0) return true;
        return false;
    }

    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override {
        ShareOpened out;
        out.error = ShareError::Unavailable;
        if (a.share.empty()) return out;
        const Ran r = Mount(a.Root(), login);
        const bool already = r.output.find("already mounted") != std::string::npos;
        if (r.code != 0 && !already) {
            out.error = GioError(r.output, login.Guest());
            out.detail = LastLine(r.output);
            return out;
        }
        for (const auto &[m, point] : OpenSystemShares()) {
            if (!m.SameShare(a)) continue;
            const fs::path folder = a.folder.empty() ? fs::path(point) : fs::path(point) / a.folder;
            if (!IsDir(folder)) return {ShareError::NoShare, "", false, folder.string()};
            return {ShareError::None, folder.string(), false, ""};
        }
        out.error = ShareError::Failed;
        out.detail = "the share was mounted, but not under " + RuntimeDir() + "/gvfs";
        return out;
    }

    ServerShares Shares(const ShareAddress &server, const ShareLogin &login) override {
        ServerShares out;
        ShareAddress s = server;
        s.share.clear(), s.folder.clear();
        const std::string url = s.Url() + "/";
        Ran r = Run({"gio", "list", url}, "", 20);
        if (r.code != 0 && !login.Guest()) { // a server that lists its shares to its users only
            Mount(s, login);
            r = Run({"gio", "list", url}, "", 20);
        }
        if (r.code != 0) {
            out.error = GioError(r.output, login.Guest()), out.detail = LastLine(r.output);
            return out;
        }
        out.error = ShareError::None;
        std::istringstream lines(r.output);
        for (std::string line; std::getline(lines, line);)
            if (!line.empty() && line.back() != '$') out.names.push_back(line);
        return out;
    }

  private:
    // gio mount asks (on its standard input): User, Domain, Password; -a: as a guest
    static Ran Mount(const ShareAddress &root, const ShareLogin &login) {
        if (login.Guest()) return Run({"gio", "mount", "-a", root.Url()}, "", 45);
        return Run({"gio", "mount", root.Url()}, login.user + "\n" + login.domain + "\n" + login.password + "\n", 45);
    }
};

} // namespace

std::unique_ptr<ShareChain> MakeSystemShares(IRemoteFiles **remote) {
    ShareSystem s;
    s.kio_fuse = KioFuseShares::Present();
    s.gvfs_smb = GvfsShares::Present();
    s.userspace = true;
    std::vector<std::unique_ptr<IShareClient>> clients;
    if (remote) *remote = nullptr;
    for (const ClientKind k : ClientOrder(s)) {
        switch (k) {
        case ClientKind::Mounted: clients.push_back(std::make_unique<MountedShares>()); break;
        case ClientKind::KioFuse: clients.push_back(std::make_unique<KioFuseShares>()); break;
        case ClientKind::Gvfs: clients.push_back(std::make_unique<GvfsShares>()); break;
        case ClientKind::Userspace: {
            auto smb2 = std::make_unique<Smb2Client>();
            if (remote) *remote = smb2.get();
            clients.push_back(std::move(smb2));
            break;
        }
        case ClientKind::Windows: break;
        }
    }
    return std::make_unique<ShareChain>(std::move(clients));
}

std::vector<std::pair<ShareAddress, std::string>> OpenSystemShares() {
    std::ifstream in("/proc/mounts");
    std::ostringstream text;
    text << in.rdbuf();
    std::vector<std::pair<ShareAddress, std::string>> out = ParseMounts(text.str());
    std::error_code ec;
    const fs::path gvfs = fs::path(RuntimeDir()) / "gvfs";
    for (fs::directory_iterator it(gvfs, ec), end; !ec && it != end; it.increment(ec))
        if (const auto a = FromGvfsName(it->path().filename().string())) out.emplace_back(*a, it->path().string());
    return out;
}

} // namespace infinity::core::shares
