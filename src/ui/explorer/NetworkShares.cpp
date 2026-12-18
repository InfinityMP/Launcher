#include "ui/explorer/NetworkShares.h"

#include <algorithm>
#include <cctype>
#include <system_error>

#include "core/platform/Paths.h"

namespace infinity::ui {

namespace fs = std::filesystem;
namespace sh = core::shares;

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

ShareResult::Status StatusOf(sh::ShareError e) {
    switch (e) {
    case sh::ShareError::None: return ShareResult::Ok;
    case sh::ShareError::NeedsLogin: return ShareResult::NeedsLogin;
    case sh::ShareError::WrongLogin: return ShareResult::WrongLogin;
    case sh::ShareError::NoShare: return ShareResult::NoShare;
    case sh::ShareError::Unreachable: return ShareResult::Unreachable;
    case sh::ShareError::TimedOut: return ShareResult::TimedOut;
    case sh::ShareError::Unavailable: return ShareResult::NoWay;
    case sh::ShareError::Failed: return ShareResult::Failed;
    }
    return ShareResult::Failed;
}

FsListing::Problem ProblemOf(sh::ShareError e) {
    switch (e) {
    case sh::ShareError::None: return FsListing::None;
    case sh::ShareError::NeedsLogin:
    case sh::ShareError::WrongLogin: return FsListing::Denied;
    case sh::ShareError::NoShare:
    case sh::ShareError::Unreachable: return FsListing::Missing;
    default: return FsListing::Unreadable;
    }
}

// The server alone, as the explorer names it: \\nas on Windows, smb://nas[:port] elsewhere.
std::string ServerPath(const sh::ShareAddress &a) {
#if defined(_WIN32)
    return "\\\\" + a.server;
#else
    return "smb://" + a.Host();
#endif
}

// smb://host/share/folder, unescaped: a remote share's paths in the explorer.
std::string SmbPath(const sh::ShareAddress &a) {
    std::string p = "smb://" + a.Host();
    if (!a.share.empty()) p += "/" + a.share;
    if (!a.share.empty() && !a.folder.empty()) p += "/" + a.folder;
    return p;
}

// A share's (or its folder's) address in the explorer: Windows' UNC path, elsewhere its smb:// one.
std::string AddressPath(const sh::ShareAddress &a) {
#if defined(_WIN32)
    return a.Unc();
#else
    return SmbPath(a);
#endif
}

std::string ServerKey(const sh::ShareAddress &a) {
    sh::ShareAddress s = a;
    s.share.clear();
    return s.Key();
}

FsPlace SharePlace(const std::string &path, const sh::ShareAddress &a) {
    FsPlace p;
    p.kind = PlaceKind::Network, p.path = path, p.name = a.share, p.detail = a.server, p.address = AddressPath(a.Root());
    return p;
}

std::string JoinFolder(const std::string &root, const std::string &folder, bool remote) {
    if (folder.empty()) return root;
    if (remote) return root + "/" + folder;
    return core::platform::ToUtf8(core::platform::FromUtf8(root) / core::platform::FromUtf8(folder));
}

} // namespace

NetworkShares::NetworkShares(fs::path remembered, const fs::path &secrets_dir)
    : secrets_(sh::MakeShareSecrets(secrets_dir)), book_(std::move(remembered), *secrets_) {
    client_ = sh::MakeSystemShares(&remote_);
}

NetworkShares::NetworkShares(fs::path remembered, std::unique_ptr<sh::ISecretStore> secrets, std::unique_ptr<sh::IShareClient> client, sh::IRemoteFiles *remote)
    : secrets_(std::move(secrets)), book_(std::move(remembered), *secrets_), client_(std::move(client)), remote_(remote) {}

std::optional<NetworkShares::Session> NetworkShares::SessionOf(const sh::ShareAddress &a) {
    std::lock_guard lock(mutex_);
    for (const Session &s : sessions_)
        if (s.share.SameShare(a)) return s;
    return std::nullopt;
}

// Who connects to a share: the remembered user (with the password kept for it), else this session's, else the
// address's own user, else a guest. nullopt: a user whose password is not known (the form asks for it).
std::optional<sh::ShareLogin> NetworkShares::KnownLogin(const sh::ShareAddress &a) {
    if (const auto s = SessionOf(a)) return s->login;
    sh::ShareLogin login;
    sh::ShareAddress who = a;
    if (const auto r = book_.Find(a)) who = *r;
    if (who.user.empty() && !a.share.empty()) {
        std::lock_guard lock(mutex_);
        for (const auto &[key, l] : server_logins_)
            if (key == ServerKey(a)) return l;
    }
    if (who.user.empty()) return login;
    login.user = who.user, login.domain = who.domain;
    const auto password = book_.Password(who);
    if (!password) return std::nullopt;
    login.password = *password;
    return login;
}

ShareResult NetworkShares::Connect(const sh::ShareAddress &a, const sh::ShareLogin &login) {
    if (a.share.empty()) { // a server alone: its shares, listed with this login
        const sh::ServerShares s = client_->Shares(a, login);
        if (s.error != sh::ShareError::None) return {StatusOf(s.error), "", s.detail, false};
        std::lock_guard lock(mutex_);
        const std::string key = ServerKey(a);
        server_logins_.erase(std::remove_if(server_logins_.begin(), server_logins_.end(), [&](const auto &kv) { return kv.first == key; }), server_logins_.end());
        server_logins_.emplace_back(key, login);
        listed_ = {key, s.names, std::chrono::steady_clock::now()};
        return {ShareResult::Ok, ServerPath(a), "", false};
    }
    const sh::ShareOpened o = client_->Open(a.Root(), login);
    if (o.error != sh::ShareError::None) return {StatusOf(o.error), "", o.detail, false};
    // the share's root is the place; the folder asked for must be in it
    const std::string root = o.remote ? SmbPath(a.Root()) : o.folder;
    const std::string folder = JoinFolder(root, a.folder, o.remote);
    {
        std::lock_guard lock(mutex_);
        sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(), [&](const Session &s) { return s.share.SameShare(a); }), sessions_.end());
        Session s;
        s.share = a.Root(), s.login = login, s.root = root, s.remote = o.remote;
        sessions_.push_back(std::move(s));
    }
    if (!a.folder.empty()) {
        const bool there = o.remote ? remote_ && remote_->Kind(a, login) == 1 : [&] {
            std::error_code ec;
            return fs::is_directory(core::platform::FromUtf8(folder), ec);
        }();
        if (!there) return {ShareResult::NoShare, "", a.folder, o.remote};
    }
    return {ShareResult::Ok, folder, "", o.remote};
}

ShareResult NetworkShares::Open(const sh::ShareForm &form) {
    if (sh::CheckForm(form) != sh::FormProblem::None) return {ShareResult::Failed, "", "", false};
    sh::ShareAddress a = sh::FormAddress(form);
    sh::ShareLogin login = sh::FormLogin(form);
    if (!login.Guest() && login.password.empty()) { // left empty: the password kept for this user, if any
        if (const auto s = SessionOf(a); s && Lower(s->login.user) == Lower(login.user) && Lower(s->login.domain) == Lower(login.domain))
            login.password = s->login.password;
        else if (const auto kept = book_.Password(a)) login.password = *kept;
    }
    ShareResult r = Connect(a, login);
    if (r.status != ShareResult::Ok || a.share.empty()) return r;
    a.user = login.user, a.domain = login.domain;
    if (form.remember) book_.Remember(a, login.password);
    else if (book_.Find(a)) book_.Forget(a);
    return r;
}

ShareResult NetworkShares::OpenKnown(const std::string &address) {
    const auto a = sh::ParseShareAddress(address);
    if (!a) return {ShareResult::NoShare, "", address, false};
    if (const auto s = SessionOf(*a); s && !a->share.empty()) { // open already: its folder
        const std::string folder = JoinFolder(s->root, a->folder, s->remote);
        if (s->remote || [&] {
                std::error_code ec;
                return fs::is_directory(core::platform::FromUtf8(folder), ec);
            }())
            return {ShareResult::Ok, folder, "", s->remote};
    }
    const auto login = KnownLogin(*a);
    if (!login) return {ShareResult::NeedsLogin, "", "", false};
    sh::ShareLogin with = *login;
    if (with.Guest() && !a->user.empty()) return {ShareResult::NeedsLogin, "", "", false}; // smb://user@...: their password
    return Connect(*a, with);
}

std::optional<sh::ShareForm> NetworkShares::FormFor(const std::string &address) {
    std::string password;
    auto a = sh::ParseShareAddress(address, &password);
    if (!a) return std::nullopt;
    if (const auto r = book_.Find(*a)) {
        sh::ShareForm f = sh::FormFor(*r);
        f.folder = a->folder.empty() ? r->folder : a->folder;
        return f;
    }
    if (const auto s = SessionOf(*a); s && a->user.empty()) a->user = s->login.user, a->domain = s->login.domain;
    sh::ShareForm f = sh::FormFor(*a);
    f.password = password;
    return f;
}

bool NetworkShares::Remembered(const std::string &address) {
    const auto a = sh::ParseShareAddress(address);
    return a && book_.Find(*a).has_value();
}

bool NetworkShares::PasswordKept(const std::string &address) {
    const auto a = sh::ParseShareAddress(address);
    if (!a) return false;
    const auto r = book_.Find(*a);
    return r && book_.Password(*r).has_value();
}

void NetworkShares::Forget(const std::string &address) {
    const auto a = sh::ParseShareAddress(address);
    if (a) book_.Forget(*a);
}

std::vector<FsPlace> NetworkShares::Places() {
    std::vector<FsPlace> out;
    std::vector<sh::ShareAddress> open;
    for (const auto &[a, point] : sh::OpenSystemShares()) {
        out.push_back(SharePlace(point, a));
        open.push_back(a);
    }
    {
        std::lock_guard lock(mutex_);
        for (const Session &s : sessions_) {
            if (std::any_of(open.begin(), open.end(), [&](const sh::ShareAddress &o) { return o.SameShare(s.share); })) continue;
            out.push_back(SharePlace(s.root, s.share));
            open.push_back(s.share);
        }
    }
    for (const sh::ShareAddress &a : book_.All()) {
        if (std::any_of(open.begin(), open.end(), [&](const sh::ShareAddress &o) { return o.SameShare(a); })) continue;
        out.push_back(SharePlace(AddressPath(a.Root()), a));
    }
    return out;
}

std::optional<FsListing> NetworkShares::ListServer(const std::string &path) {
    const auto a = sh::ParseShareAddress(path);
    if (!a || !a->share.empty()) return std::nullopt;
    FsListing l;
    l.path = path;
    std::vector<std::string> names;
    const std::string key = ServerKey(*a);
    bool fresh = false;
    {
        std::lock_guard lock(mutex_);
        if (listed_.key == key && std::chrono::steady_clock::now() - listed_.when < std::chrono::seconds(10)) names = listed_.names, fresh = true;
    }
    if (!fresh) {
        sh::ShareLogin login;
        {
            std::lock_guard lock(mutex_);
            for (const auto &[k, lg] : server_logins_)
                if (k == key) login = lg;
        }
        const sh::ServerShares s = client_->Shares(*a, login);
        if (s.error != sh::ShareError::None) {
            l.problem = ProblemOf(s.error);
            return l;
        }
        names = s.names;
    }
    for (const std::string &name : names) {
        sh::ShareAddress s = *a;
        s.share = name;
        FsEntry e;
        e.name = name, e.path = AddressPath(s), e.folder = true;
        l.entries.push_back(std::move(e));
    }
    return l;
}

std::optional<sh::ShareAddress> NetworkShares::RemoteAddress(const std::string &path) {
    if (Lower(path.substr(0, 6)) != "smb://") return std::nullopt;
    const std::string rest = path.substr(6);
    const size_t slash = rest.find('/');
    auto a = sh::ParseShareAddress("smb://" + rest.substr(0, slash));
    if (!a || slash == std::string::npos) return std::nullopt;
    std::string tail = rest.substr(slash + 1);
    while (!tail.empty() && tail.back() == '/') tail.pop_back();
    const size_t next = tail.find('/');
    a->share = tail.substr(0, next);
    a->folder = next == std::string::npos ? "" : tail.substr(next + 1);
    if (a->share.empty()) return std::nullopt;
    return a;
}

bool NetworkShares::IsRemote(const std::string &path) {
    const auto a = RemoteAddress(path);
    if (!a || !remote_) return false;
    const auto s = SessionOf(*a);
    return s && s->remote;
}

std::optional<FsListing> NetworkShares::ListRemote(const std::string &path) {
    const auto a = RemoteAddress(path);
    if (!a || !remote_) return std::nullopt;
    const auto s = SessionOf(*a);
    if (!s || !s->remote) return std::nullopt;
    const sh::RemoteListing r = remote_->List(*a, s->login);
    FsListing l;
    l.path = path;
    l.problem = ProblemOf(r.error);
    std::string base = path;
    while (base.size() > 6 && base.back() == '/') base.pop_back();
    for (const sh::RemoteEntry &e : r.entries) {
        FsEntry x;
        x.name = e.name, x.path = base + "/" + e.name, x.folder = e.folder, x.size = e.size, x.mtime = e.mtime;
        x.hidden = !e.name.empty() && e.name[0] == '.';
        l.entries.push_back(std::move(x));
    }
    return l;
}

int NetworkShares::KindRemote(const std::string &path) {
    const auto a = RemoteAddress(path);
    if (!a || !remote_) return -1;
    const auto s = SessionOf(*a);
    if (!s || !s->remote) return -1;
    return remote_->Kind(*a, s->login);
}

sh::RemoteCopy NetworkShares::CopyRemote(const std::string &path, const fs::path &to, const sh::CopyProgress &progress) {
    const auto a = RemoteAddress(path);
    const auto s = a ? SessionOf(*a) : std::nullopt;
    if (!a || !remote_ || !s || !s->remote) return {sh::ShareError::NoShare, false, path};
    return remote_->Copy(*a, s->login, to, progress);
}

} // namespace infinity::ui
