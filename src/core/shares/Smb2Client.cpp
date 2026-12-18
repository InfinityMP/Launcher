#include "core/shares/Smb2Client.h"

#include <fcntl.h>
#include <poll.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <vector>

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/libsmb2-dcerpc.h>
#include <smb2/libsmb2-dcerpc-srvsvc.h>

namespace infinity::core::shares {

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kChunk = 1024 * 1024; // a read at a time (less when the server takes less)

// An answer of an async call.
struct Wait {
    bool done = false;
    int status = 0;
    std::vector<std::string> names; // share enum's
};

void Answered(struct smb2_context *, int status, void *, void *private_data) {
    auto *w = static_cast<Wait *>(private_data);
    w->done = true;
    w->status = status;
}

void SharesAnswered(struct smb2_context *c, int status, void *command_data, void *private_data) {
    auto *w = static_cast<Wait *>(private_data);
    w->done = true;
    w->status = status;
    if (status != 0 || !command_data) return;
    auto *rep = static_cast<struct srvsvc_NetrShareEnum_rep *>(command_data);
    const auto &level1 = rep->ses.ShareInfo.Level1;
    for (uint32_t i = 0; level1.Buffer && i < level1.EntriesRead; ++i) {
        const struct srvsvc_SHARE_INFO_1 &s = level1.Buffer->share_info_1[i];
        const std::string name = s.netname.utf8 ? s.netname.utf8 : "";
        const bool disk = (s.type & 3u) == 0u, hidden = (s.type & 0x80000000u) != 0u;
        if (disk && !hidden && !name.empty() && name.back() != '$') w->names.push_back(name);
    }
    smb2_free_data(c, rep);
}

// Serves the connection until the answer came, the seconds ran out or it broke. false: no answer.
bool Pump(struct smb2_context *c, Wait &w, int seconds, bool *timed_out) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    *timed_out = false;
    while (!w.done) {
        if (std::chrono::steady_clock::now() > until) {
            *timed_out = true;
            return false;
        }
        struct pollfd pfd {};
        pfd.fd = smb2_get_fd(c);
        pfd.events = static_cast<short>(smb2_which_events(c));
        if (pfd.fd < 0) return false;
        if (poll(&pfd, 1, 200) < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (pfd.revents == 0) continue;
        if (smb2_service(c, pfd.revents) < 0) return false;
    }
    return true;
}

ShareError ErrorOf(struct smb2_context *c, int status, bool guest, bool timed_out) {
    if (timed_out) return ShareError::TimedOut;
    switch (static_cast<uint32_t>(smb2_get_nterror(c))) {
    case SMB2_STATUS_LOGON_FAILURE:
    case SMB2_STATUS_WRONG_PASSWORD:
    case SMB2_STATUS_NO_SUCH_USER:
    case SMB2_STATUS_ACCOUNT_RESTRICTION:
    case SMB2_STATUS_PASSWORD_EXPIRED:
    case SMB2_STATUS_ACCOUNT_DISABLED:
    case SMB2_STATUS_ACCOUNT_LOCKED_OUT:
    case SMB2_STATUS_INVALID_LOGON_TYPE:
    case SMB2_STATUS_LOGON_TYPE_NOT_GRANTED:
    case SMB2_STATUS_ACCESS_DENIED:
    case SMB2_STATUS_NETWORK_ACCESS_DENIED: return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    case SMB2_STATUS_BAD_NETWORK_NAME:
    case SMB2_STATUS_OBJECT_NAME_NOT_FOUND:
    case SMB2_STATUS_OBJECT_PATH_NOT_FOUND:
    case SMB2_STATUS_NO_SUCH_FILE:
    case SMB2_STATUS_NOT_A_DIRECTORY: return ShareError::NoShare;
    case SMB2_STATUS_IO_TIMEOUT: return ShareError::TimedOut;
    default: break;
    }
    const int e = -status;
    if (e == ETIMEDOUT) return ShareError::TimedOut;
    if (e == ECONNREFUSED || e == EHOSTUNREACH || e == ENETUNREACH || e == EHOSTDOWN) return ShareError::Unreachable;
    if (e == EACCES || e == EPERM) return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    if (e == ENOENT || e == ENOTDIR) return ShareError::NoShare;
    const std::string why = smb2_get_error(c) ? smb2_get_error(c) : "";
    if (why.find("getaddrinfo") != std::string::npos || why.find("onnect") != std::string::npos || why.find("resolve") != std::string::npos)
        return ShareError::Unreachable;
    if (why.find("imeout") != std::string::npos) return ShareError::TimedOut;
    return ShareError::Failed;
}

// A connection to a share (or IPC$), as a login (guest: anonymous, or the server's "guest" account).
struct Connection {
    struct smb2_context *c = nullptr;
    ShareError error = ShareError::Failed;
    std::string detail;

    Connection() = default;
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;
    ~Connection() {
        if (!c) return;
        if (error == ShareError::None) smb2_disconnect_share(c);
        smb2_destroy_context(c);
    }

    void Open(const ShareAddress &a, const std::string &share, const ShareLogin &login, bool guest_account) {
        c = smb2_init_context();
        if (!c) {
            detail = "no memory";
            return;
        }
        smb2_set_security_mode(c, SMB2_NEGOTIATE_SIGNING_ENABLED);
        smb2_set_timeout(c, Smb2Client::kCommandSeconds);
        if (!login.Guest()) {
            smb2_set_user(c, login.user.c_str());
            smb2_set_password(c, login.password.c_str());
            if (!login.domain.empty()) smb2_set_domain(c, login.domain.c_str());
        } else if (guest_account) {
            smb2_set_user(c, "guest");
            smb2_set_password(c, "");
        } else {
            smb2_set_user(c, ""); // an empty user and no password: an anonymous session
            smb2_set_password(c, nullptr);
        }
        Wait w;
        const std::string host = a.Host();
        if (smb2_connect_share_async(c, host.c_str(), share.c_str(), nullptr, Answered, &w) != 0) {
            error = ErrorOf(c, -EIO, login.Guest(), false);
            detail = smb2_get_error(c) ? smb2_get_error(c) : "";
            return;
        }
        bool timed_out = false;
        if (!Pump(c, w, Smb2Client::kConnectSeconds, &timed_out) || w.status != 0) {
            error = ErrorOf(c, w.done ? w.status : -EIO, login.Guest(), timed_out);
            detail = smb2_get_error(c) ? smb2_get_error(c) : "";
            if (!w.done) { // the call is still out: a context that is let go must not answer into w
                smb2_destroy_context(c);
                c = nullptr;
            }
            return;
        }
        error = ShareError::None;
    }
};

// A guest is let in anonymously, else as the server's guest account (Samba's "map to guest", a NAS's guest).
std::unique_ptr<Connection> Connect(const ShareAddress &a, const std::string &share, const ShareLogin &login) {
    auto conn = std::make_unique<Connection>();
    conn->Open(a, share, login, false);
    if (conn->error == ShareError::NeedsLogin && login.Guest()) {
        auto second = std::make_unique<Connection>();
        second->Open(a, share, login, true);
        if (second->error == ShareError::None) return second;
    }
    return conn;
}

int KindAt(struct smb2_context *c, const std::string &path, struct smb2_stat_64 *st) {
    if (path.empty()) return 1;
    if (smb2_stat(c, path.c_str(), st) < 0) return -1;
    return st->smb2_type == SMB2_TYPE_DIRECTORY ? 1 : 0;
}

std::string Join(const std::string &a, const std::string &b) { return a.empty() ? b : a + "/" + b; }

} // namespace

struct Smb2Client::Session {
    std::string key; // the share and the login it was opened as
    std::unique_ptr<Connection> conn;
};

Smb2Client::Smb2Client() = default;
Smb2Client::~Smb2Client() = default;

ShareOpened Smb2Client::Open(const ShareAddress &a, const ShareLogin &login) {
    ShareOpened out;
    if (a.share.empty()) {
        out.error = ShareError::Unavailable;
        return out;
    }
    auto conn = Connect(a, a.share, login);
    out.error = conn->error, out.detail = conn->detail;
    if (conn->error != ShareError::None) return out;
    struct smb2_stat_64 st {};
    const int kind = KindAt(conn->c, a.folder, &st);
    if (kind != 1) {
        out.error = ShareError::NoShare;
        out.detail = kind == 0 ? "not a folder: " + a.folder : "no folder " + a.folder;
        return out;
    }
    // A share's root answers a stat even for a guest it will not let list it: opened only when it can be read.
    if (struct smb2dir *dir = smb2_opendir(conn->c, a.folder.c_str())) {
        smb2_closedir(conn->c, dir);
    } else {
        out.error = ErrorOf(conn->c, -EIO, login.Guest(), false);
        out.detail = smb2_get_error(conn->c) ? smb2_get_error(conn->c) : "";
        return out;
    }
    ShareAddress plain = a;
    plain.user.clear(), plain.domain.clear();
    out.folder = plain.Url();
    out.remote = true;
    std::lock_guard lock(mutex_);
    kept_ = std::make_unique<Session>();
    kept_->key = a.Key() + "\n" + login.domain + ";" + login.user + "\n" + login.password;
    kept_->conn = std::move(conn);
    return out;
}

ServerShares Smb2Client::Shares(const ShareAddress &server, const ShareLogin &login) {
    ServerShares out;
    auto conn = Connect(server, "IPC$", login);
    out.error = conn->error, out.detail = conn->detail;
    if (conn->error != ShareError::None) return out;
    Wait w;
    if (smb2_share_enum_async(conn->c, SHARE_INFO_1, SharesAnswered, &w) != 0) {
        out.error = ShareError::Failed, out.detail = smb2_get_error(conn->c) ? smb2_get_error(conn->c) : "";
        return out;
    }
    bool timed_out = false;
    if (!Pump(conn->c, w, kCommandSeconds, &timed_out) || w.status != 0) {
        out.error = ErrorOf(conn->c, w.done ? w.status : -EIO, login.Guest(), timed_out);
        out.detail = smb2_get_error(conn->c) ? smb2_get_error(conn->c) : "";
        if (!w.done) smb2_destroy_context(conn->c), conn->c = nullptr;
        return out;
    }
    out.error = ShareError::None;
    out.names = std::move(w.names);
    std::sort(out.names.begin(), out.names.end());
    return out;
}

RemoteListing Smb2Client::List(const ShareAddress &folder, const ShareLogin &login) {
    RemoteListing out;
    std::lock_guard lock(mutex_);
    const std::string key = folder.Key() + "\n" + login.domain + ";" + login.user + "\n" + login.password;
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!kept_ || kept_->key != key || !kept_->conn || !kept_->conn->c) {
            kept_ = std::make_unique<Session>();
            kept_->key = key;
            kept_->conn = Connect(folder, folder.share, login);
        }
        Connection &conn = *kept_->conn;
        if (conn.error != ShareError::None) {
            out.error = conn.error, out.detail = conn.detail;
            kept_.reset();
            return out;
        }
        struct smb2dir *dir = smb2_opendir(conn.c, folder.folder.c_str());
        if (!dir) {
            out.error = ErrorOf(conn.c, -EIO, login.Guest(), false);
            out.detail = smb2_get_error(conn.c) ? smb2_get_error(conn.c) : "";
            if (out.error == ShareError::Failed && attempt == 0) { // the kept connection broke: once more, anew
                kept_.reset();
                continue;
            }
            return out;
        }
        out.error = ShareError::None;
        for (struct smb2dirent *e; (e = smb2_readdir(conn.c, dir)) != nullptr;) {
            const std::string name = e->name ? e->name : "";
            if (name.empty() || name == "." || name == "..") continue;
            RemoteEntry r;
            r.name = name;
            r.folder = e->st.smb2_type == SMB2_TYPE_DIRECTORY;
            r.size = r.folder ? -1 : static_cast<long long>(e->st.smb2_size);
            r.mtime = static_cast<long long>(e->st.smb2_mtime);
            out.entries.push_back(std::move(r));
        }
        smb2_closedir(conn.c, dir);
        return out;
    }
    return out;
}

int Smb2Client::Kind(const ShareAddress &path, const ShareLogin &login) {
    if (path.share.empty()) return 1;
    std::lock_guard lock(mutex_);
    const std::string key = path.Key() + "\n" + login.domain + ";" + login.user + "\n" + login.password;
    if (!kept_ || kept_->key != key || !kept_->conn || !kept_->conn->c) {
        kept_ = std::make_unique<Session>();
        kept_->key = key;
        kept_->conn = Connect(path, path.share, login);
    }
    if (kept_->conn->error != ShareError::None) {
        kept_.reset();
        return -1;
    }
    struct smb2_stat_64 st {};
    return KindAt(kept_->conn->c, path.folder, &st);
}

RemoteCopy Smb2Client::Copy(const ShareAddress &from, const ShareLogin &login, const fs::path &to, const CopyProgress &progress) {
    RemoteCopy out;
    auto conn = Connect(from, from.share, login); // a connection of its own: the explorer may list meanwhile
    out.error = conn->error, out.detail = conn->detail;
    if (conn->error != ShareError::None) return out;
    struct smb2_context *c = conn->c;
    struct smb2_stat_64 st {};
    const int kind = KindAt(c, from.folder, &st);
    if (kind < 0) {
        out.error = ShareError::NoShare, out.detail = smb2_get_error(c) ? smb2_get_error(c) : "";
        return out;
    }
    // what to copy: (path in the share, where here, bytes); folders first, made as they come
    struct Item {
        std::string path;
        fs::path here;
        uint64_t size = 0;
        bool folder = false;
    };
    std::vector<Item> items;
    uint64_t total = 0;
    if (kind == 0) {
        items.push_back({from.folder, to, st.smb2_size, false});
        total = st.smb2_size;
    } else {
        std::vector<std::pair<std::string, fs::path>> pending{{from.folder, to}};
        items.push_back({from.folder, to, 0, true});
        while (!pending.empty()) {
            const auto [dir_path, dir_here] = pending.back();
            pending.pop_back();
            struct smb2dir *dir = smb2_opendir(c, dir_path.c_str());
            if (!dir) {
                out.error = ErrorOf(c, -EIO, login.Guest(), false), out.detail = smb2_get_error(c) ? smb2_get_error(c) : "";
                return out;
            }
            for (struct smb2dirent *e; (e = smb2_readdir(c, dir)) != nullptr;) {
                const std::string name = e->name ? e->name : "";
                if (name.empty() || name == "." || name == "..") continue;
                Item it{Join(dir_path, name), dir_here / fs::path(name), e->st.smb2_size, e->st.smb2_type == SMB2_TYPE_DIRECTORY};
                if (it.folder) pending.emplace_back(it.path, it.here), it.size = 0;
                total += it.size;
                items.push_back(std::move(it));
            }
            smb2_closedir(c, dir);
        }
    }
    auto fail = [&](ShareError e, const std::string &why) {
        std::error_code ec;
        fs::remove_all(to, ec);
        out.error = e, out.detail = why;
        return out;
    };
    const uint32_t chunk = std::min(kChunk, std::max<uint32_t>(64 * 1024, smb2_get_max_read_size(c)));
    std::vector<uint8_t> buffer(chunk);
    uint64_t done = 0;
    if (progress && !progress(0, total)) {
        out.cancelled = true;
        return fail(ShareError::Failed, "cancelled");
    }
    for (const Item &it : items) {
        std::error_code ec;
        if (it.folder) {
            fs::create_directories(it.here, ec);
            if (ec) return fail(ShareError::Failed, ec.message());
            continue;
        }
        fs::create_directories(it.here.parent_path(), ec);
        struct smb2fh *fh = smb2_open(c, it.path.c_str(), O_RDONLY);
        if (!fh) return fail(ErrorOf(c, -EIO, login.Guest(), false), smb2_get_error(c) ? smb2_get_error(c) : it.path);
        std::ofstream file(it.here, std::ios::binary | std::ios::trunc);
        if (!file) {
            smb2_close(c, fh);
            return fail(ShareError::Failed, "cannot write " + it.here.string());
        }
        for (uint64_t offset = 0;;) {
            const int n = smb2_pread(c, fh, buffer.data(), chunk, offset);
            if (n < 0) {
                const std::string why = smb2_get_error(c) ? smb2_get_error(c) : "read failed";
                smb2_close(c, fh);
                file.close();
                return fail(ErrorOf(c, n, login.Guest(), false), why);
            }
            if (n == 0) break;
            file.write(reinterpret_cast<const char *>(buffer.data()), n);
            if (!file) {
                smb2_close(c, fh);
                file.close();
                return fail(ShareError::Failed, "cannot write " + it.here.string());
            }
            offset += static_cast<uint64_t>(n), done += static_cast<uint64_t>(n);
            if (progress && !progress(done, std::max(total, done))) {
                smb2_close(c, fh);
                file.close();
                out.cancelled = true;
                return fail(ShareError::Failed, "cancelled");
            }
        }
        smb2_close(c, fh);
    }
    out.error = ShareError::None;
    return out;
}

} // namespace infinity::core::shares
