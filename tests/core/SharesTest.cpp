// Network shares: the addresses as players paste them, the form, the order of the ways to open a share, the
// remembered shares (never a password in their file), what Linux's tools say, and the explorer's side with a fake
// client. A real server: INFINITY_SMB_TEST (see the last case).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "core/shares/SecretStore.h"
#include "core/shares/ShareAddress.h"
#include "core/shares/ShareBook.h"
#include "core/shares/ShareClient.h"
#include "core/shares/ShareWords.h"
#include "ui/explorer/NetworkShares.h"

#if !defined(_WIN32)
#include "core/shares/Smb2Client.h"
#endif

using namespace infinity::core::shares;
namespace fs = std::filesystem;

namespace {

fs::path TempDir(const char *name) {
    const fs::path dir = fs::temp_directory_path() / (std::string("infinity-shares-") + name);
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

std::string ReadAll(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

} // namespace

TEST_CASE("shares: every address form a player pastes") {
    std::string password;
    auto a = ParseShareAddress("\\\\nas\\games\\Mario Kart\\mkw.nup");
    REQUIRE(a);
    CHECK(a->server == "nas");
    CHECK(a->share == "games");
    CHECK(a->folder == "Mario Kart/mkw.nup");
    CHECK(a->port == 0);

    a = ParseShareAddress("//nas/games/");
    REQUIRE(a);
    CHECK(a->share == "games");
    CHECK(a->folder.empty());

    a = ParseShareAddress("smb://WORKGROUP;me:s%3Acret%40@nas.local:4450/Game%20Copies/mkw", &password);
    REQUIRE(a);
    CHECK(a->server == "nas.local");
    CHECK(a->port == 4450);
    CHECK(a->domain == "WORKGROUP");
    CHECK(a->user == "me");
    CHECK(password == "s:cret@");
    CHECK(a->share == "Game Copies");
    CHECK(a->folder == "mkw");
    CHECK(a->Url() == "smb://nas.local:4450/Game%20Copies/mkw"); // never the user unless asked, never the password
    CHECK(a->Url(true) == "smb://WORKGROUP;me@nas.local:4450/Game%20Copies/mkw");
    CHECK(a->Unc() == "\\\\nas.local\\Game Copies\\mkw");

    a = ParseShareAddress("smb://me@192.168.1.20/games");
    REQUIRE(a);
    CHECK(a->server == "192.168.1.20");
    CHECK(a->user == "me");

    a = ParseShareAddress("smb://[fe80::1]:445/games");
    REQUIRE(a);
    CHECK(a->server == "fe80::1");
    CHECK(a->port == 0); // 445 is SMB's own
    CHECK(a->Host() == "[fe80::1]");

    a = ParseShareAddress("SMB://NAS");
    REQUIRE(a);
    CHECK(a->share.empty());

    // bare: what the server's field takes
    CHECK_FALSE(ParseShareAddress("nas/games"));
    a = ParseShareAddress("nas/games/mkw", nullptr, true);
    REQUIRE(a);
    CHECK(a->share == "games");
    a = ParseShareAddress("192.168.1.20:4450", nullptr, true);
    REQUIRE(a);
    CHECK(a->port == 4450);
    a = ParseShareAddress("me@nas/games", nullptr, true);
    REQUIRE(a);
    CHECK(a->user == "me");

    CHECK_FALSE(ParseShareAddress("C:\\Games"));
    CHECK_FALSE(ParseShareAddress("smb://"));
    CHECK_FALSE(ParseShareAddress("\\\\-bad\\x"));
    CHECK_FALSE(ParseShareAddress("smb://nas:99999/x"));
    CHECK_FALSE(ParseShareAddress("smb://na s/x"));
    CHECK(ParseShareAddress("\\\\NAS\\Games")->SameShare(*ParseShareAddress("smb://nas/games/sub")));
    CHECK_FALSE(ParseShareAddress("smb://nas:4450/games")->SameShare(*ParseShareAddress("smb://nas/games")));
}

TEST_CASE("shares: a whole address pasted in the server's field fills the form") {
    ShareForm f;
    f.server = "smb://CORP;alice:pw@files.corp:4450/Games/Wii/MKW";
    CHECK(SpreadAddress(f));
    CHECK(f.server == "files.corp");
    CHECK(f.share == "Games");
    CHECK(f.folder == "Wii/MKW");
    CHECK(f.port == "4450");
    CHECK(f.auth);
    CHECK(f.user == "alice");
    CHECK(f.domain == "CORP");
    CHECK(f.password == "pw");

    ShareForm g;
    g.server = "\\\\nas\\games";
    CHECK(SpreadAddress(g));
    CHECK(g.server == "nas");
    CHECK(g.share == "games");
    CHECK_FALSE(g.auth);

    ShareForm plain;
    plain.server = "192.168.1.20";
    CHECK_FALSE(SpreadAddress(plain)); // a server alone stays
    plain.server = "fe80::1";
    CHECK_FALSE(SpreadAddress(plain));
    CHECK(plain.server == "fe80::1");
}

TEST_CASE("shares: what stops the form") {
    ShareForm f;
    CHECK(CheckForm(f) == FormProblem::NoServer);
    f.server = "my nas";
    CHECK(CheckForm(f) == FormProblem::BadServer);
    f.server = "nas";
    CHECK(CheckForm(f) == FormProblem::None); // a server alone: its shares are listed
    f.port = "70000";
    CHECK(CheckForm(f) == FormProblem::BadPort);
    f.port = "445";
    f.share = "games/wii";
    CHECK(CheckForm(f) == FormProblem::BadShare);
    f.share = "games";
    f.auth = true;
    CHECK(CheckForm(f) == FormProblem::NoUser);
    f.user = "CORP\\alice";
    f.password = "pw";
    CHECK(CheckForm(f) == FormProblem::None);
    const ShareAddress a = FormAddress(f);
    CHECK(a.domain == "CORP");
    CHECK(a.user == "alice");
    CHECK(a.port == 0);
    const ShareLogin l = FormLogin(f);
    CHECK(l.user == "alice");
    CHECK(l.password == "pw");
    f.auth = false; // a guest: the user typed before is not used
    CHECK(FormLogin(f).Guest());
    CHECK(FormAddress(f).user.empty());
}

TEST_CASE("shares: the ways to try, in order, and when the chain stops") {
    ShareSystem windows;
    windows.windows = true;
    CHECK(ClientOrder(windows) == std::vector<ClientKind>{ClientKind::Windows});
    ShareSystem steamos; // SteamOS 3.9: kio-fuse, no GVfs
    steamos.kio_fuse = true, steamos.userspace = true;
    CHECK(ClientOrder(steamos) == std::vector<ClientKind>{ClientKind::Mounted, ClientKind::KioFuse, ClientKind::Userspace});
    ShareSystem gnome;
    gnome.gvfs_smb = true, gnome.userspace = true;
    CHECK(ClientOrder(gnome) == std::vector<ClientKind>{ClientKind::Mounted, ClientKind::Gvfs, ClientKind::Userspace});
    ShareSystem bare;
    bare.userspace = true;
    CHECK(ClientOrder(bare) == std::vector<ClientKind>{ClientKind::Mounted, ClientKind::Userspace});

    CHECK(StopsChain(ShareError::None));
    CHECK(StopsChain(ShareError::Unreachable));
    CHECK(StopsChain(ShareError::TimedOut));
    CHECK_FALSE(StopsChain(ShareError::NeedsLogin)); // the next way may say more (or let the guest in)
    CHECK_FALSE(StopsChain(ShareError::Failed));
    CHECK(MoreTelling(ShareError::Unavailable, ShareError::Failed) == ShareError::Failed);
    CHECK(MoreTelling(ShareError::NeedsLogin, ShareError::WrongLogin) == ShareError::WrongLogin);
    CHECK(MoreTelling(ShareError::WrongLogin, ShareError::Failed) == ShareError::WrongLogin);
}

namespace {

// A way that answers what it is told, and counts its calls.
class FakeClient final : public IShareClient {
  public:
    explicit FakeClient(ShareOpened answer, std::string name = "fake") : answer_(std::move(answer)), name_(std::move(name)) {}
    std::string_view Name() const override { return name_; }
    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override {
        calls++;
        last_login = login;
        last = a;
        return answer_;
    }
    ServerShares Shares(const ShareAddress &, const ShareLogin &login) override {
        last_login = login;
        ServerShares s;
        s.error = answer_.error;
        if (answer_.error == ShareError::None) s.names = {"games", "media"};
        return s;
    }
    int calls = 0;
    ShareLogin last_login;
    ShareAddress last;

  private:
    ShareOpened answer_;
    std::string name_;
};

} // namespace

TEST_CASE("shares: the chain answers with the first way that opens, else the most telling failure") {
    auto unavailable = std::make_unique<FakeClient>(ShareOpened{ShareError::Unavailable, "", false, ""});
    auto refused = std::make_unique<FakeClient>(ShareOpened{ShareError::NeedsLogin, "", false, "EIO"});
    auto opens = std::make_unique<FakeClient>(ShareOpened{ShareError::None, "smb://nas/games", true, ""});
    FakeClient *third = opens.get();
    std::vector<std::unique_ptr<IShareClient>> clients;
    clients.push_back(std::move(unavailable));
    clients.push_back(std::move(refused));
    clients.push_back(std::move(opens));
    ShareChain chain(std::move(clients));
    const ShareOpened r = chain.Open(*ParseShareAddress("smb://nas/games"), {});
    CHECK(r.error == ShareError::None);
    CHECK(r.remote);
    CHECK(third->calls == 1);

    std::vector<std::unique_ptr<IShareClient>> failing;
    failing.push_back(std::make_unique<FakeClient>(ShareOpened{ShareError::NeedsLogin, "", false, ""}));
    failing.push_back(std::make_unique<FakeClient>(ShareOpened{ShareError::Failed, "", false, "odd"}));
    ShareChain chain2(std::move(failing));
    CHECK(chain2.Open(*ParseShareAddress("smb://nas/games"), {}).error == ShareError::NeedsLogin);

    auto gone = std::make_unique<FakeClient>(ShareOpened{ShareError::Unreachable, "", false, ""});
    auto never = std::make_unique<FakeClient>(ShareOpened{ShareError::None, "/x", false, ""});
    FakeClient *after = never.get();
    std::vector<std::unique_ptr<IShareClient>> unreachable;
    unreachable.push_back(std::move(gone));
    unreachable.push_back(std::move(never));
    ShareChain chain3(std::move(unreachable));
    CHECK(chain3.Open(*ParseShareAddress("smb://nas/games"), {}).error == ShareError::Unreachable);
    CHECK(after->calls == 0); // a server that does not answer is not asked again another way
}

TEST_CASE("shares: remembered shares keep no password in their file") {
    const fs::path dir = TempDir("book");
    SessionSecrets secrets;
    ShareBook book(dir / "shares.txt", secrets);
    ShareAddress a = *ParseShareAddress("smb://nas/games/wii");
    a.user = "alice", a.domain = "CORP";
    book.Remember(a, "hunter2-secret");
    ShareAddress guest = *ParseShareAddress("\\\\media\\movies");
    book.Remember(guest, "");
    const std::string file = ReadAll(dir / "shares.txt");
    CHECK(file.find("hunter2") == std::string::npos);
    CHECK(file.find("CORP;alice@nas") != std::string::npos);
    CHECK(book.All().size() == 2);
    CHECK(book.Password(a) == std::optional<std::string>("hunter2-secret"));
    const auto found = book.Find(*ParseShareAddress("smb://NAS/Games"));
    REQUIRE(found);
    CHECK(found->user == "alice");
    CHECK(found->folder == "wii");
    // another user for the same share: the first one's password goes
    ShareAddress bob = a;
    bob.user = "bob", bob.domain.clear();
    book.Remember(bob, "pw2");
    CHECK_FALSE(secrets.Get("smb nas:445/games corp;alice").has_value());
    CHECK(book.All().size() == 2);
    book.Forget(bob);
    CHECK(book.All().size() == 1);
    CHECK_FALSE(book.Password(bob).has_value());
    CHECK(ReadAll(dir / "shares.txt").find("pw2") == std::string::npos);
    // a hand-written line with a password: read without it
    {
        std::ofstream out(dir / "shares.txt", std::ios::app);
        out << "smb://eve:leaked@nas2/x\n";
    }
    const auto all = book.All();
    CHECK(all.size() == 2);
    book.Remember(*ParseShareAddress("smb://nas3/y"), "");
    CHECK(ReadAll(dir / "shares.txt").find("leaked") == std::string::npos);
}

#if defined(_WIN32)
TEST_CASE("shares: Windows keeps a remembered password with the data protection API") {
    const fs::path dir = TempDir("dpapi");
    SystemSecrets secrets(dir);
    CHECK(secrets.Lasting());
    CHECK(secrets.Put("smb nas:445/games ;alice", "hunter2-secret"));
    CHECK(secrets.Get("smb nas:445/games ;alice") == std::optional<std::string>("hunter2-secret"));
    CHECK_FALSE(secrets.Get("smb nas:445/games ;bob").has_value());
    for (const auto &e : fs::directory_iterator(dir)) CHECK(ReadAll(e.path()).find("hunter2") == std::string::npos); // protected, not plain
    secrets.Erase("smb nas:445/games ;alice");
    CHECK_FALSE(secrets.Get("smb nas:445/games ;alice").has_value());
    CHECK(MakeShareSecrets(dir)->Lasting());
}
#else
TEST_CASE("shares: elsewhere a remembered password lasts the session only") { CHECK_FALSE(MakeShareSecrets(TempDir("session"))->Lasting()); }
#endif

TEST_CASE("shares: what Linux's tools say") {
    const auto mounts = ParseMounts("//nas/games /mnt/games cifs rw,relatime 0 0\n"
                                    "/dev/sda1 / ext4 rw 0 0\n"
                                    "//nas/Game\\040Copies /run/media/deck/Game\\040Copies smb3 rw 0 0\n");
    REQUIRE(mounts.size() == 2);
    CHECK(mounts[0].first.share == "games");
    CHECK(mounts[0].second == "/mnt/games");
    CHECK(mounts[1].first.share == "Game Copies");
    CHECK(mounts[1].second == "/run/media/deck/Game Copies");

    const auto g = FromGvfsName("smb-share:domain=WG,server=nas,share=games,user=me");
    REQUIRE(g);
    CHECK(g->server == "nas");
    CHECK(g->share == "games");
    CHECK_FALSE(FromGvfsName("sftp:host=x"));

    ShareLogin login;
    login.user = "me", login.domain = "WG", login.password = "p@ss:w/rd";
    CHECK(KioFuseUrl(*ParseShareAddress("smb://nas/Game Copies/x"), login) == "smb://WG;me:p%40ss%3Aw%2Frd@nas/Game%20Copies/x");
    CHECK(KioFuseUrl(*ParseShareAddress("smb://nas/games"), {}) == "smb://nas/games");
    CHECK(KioFuseError("org.kde.KIOFuse.Error: Input/output error", true) == ShareError::NeedsLogin);
    CHECK(KioFuseError("Input/output error", false) == ShareError::WrongLogin);
    CHECK(KioFuseError("org.freedesktop.DBus.Error.ServiceUnknown: The name is not activatable", true) == ShareError::Unavailable);
    CHECK(KioFuseError("No such file or directory", true) == ShareError::NoShare);
    CHECK(KioFuseError("Connection timed out", true) == ShareError::TimedOut);
    CHECK(GdbusString("('/run/user/1000/kio-fuse-ZatiVo/smb/nas/games',)\n") == "/run/user/1000/kio-fuse-ZatiVo/smb/nas/games");
    CHECK(GdbusString("Error: x").empty());
    CHECK(GioError("gio: smb://nas/games: Password dialog cancelled", true) == ShareError::NeedsLogin);
}

namespace {

// A remote share's files: one folder with one file.
class FakeRemote final : public IRemoteFiles {
  public:
    RemoteListing List(const ShareAddress &folder, const ShareLogin &login) override {
        last_login = login;
        RemoteListing l;
        l.error = folder.folder.empty() ? ShareError::None : ShareError::NoShare;
        if (folder.folder.empty()) l.entries = {{"Wii", true, -1, 0}, {"mkw.iso", false, 4, 1700000000}};
        return l;
    }
    int Kind(const ShareAddress &path, const ShareLogin &) override { return path.folder.empty() || path.folder == "Wii" ? 1 : path.folder == "mkw.iso" ? 0 : -1; }
    RemoteCopy Copy(const ShareAddress &from, const ShareLogin &, const fs::path &to, const CopyProgress &progress) override {
        if (progress && !progress(2, 4)) return {ShareError::Failed, true, "cancelled"};
        std::ofstream(to, std::ios::binary) << from.folder;
        return {ShareError::None, false, ""};
    }
    ShareLogin last_login;
};

} // namespace

TEST_CASE("shares: the explorer's side, the form to a remote share and back") {
    using infinity::ui::NetworkShares;
    using infinity::ui::ShareResult;
    const fs::path dir = TempDir("explorer");
    auto client = std::make_unique<FakeClient>(ShareOpened{ShareError::None, "", true, ""});
    FakeClient *fake = client.get();
    FakeRemote remote;
    NetworkShares shares(dir / "shares.txt", std::make_unique<SessionSecrets>(), std::move(client), &remote);

    ShareForm f;
    f.server = "nas", f.share = "games", f.auth = true, f.user = "alice", f.password = "hunter2-secret", f.remember = true;
    const ShareResult r = shares.Open(f);
    CHECK(r.status == ShareResult::Ok);
    CHECK(r.remote);
    CHECK(r.path == "smb://nas/games");
    CHECK(fake->last_login.password == "hunter2-secret");
    CHECK(ReadAll(dir / "shares.txt").find("hunter2") == std::string::npos);
    CHECK(shares.Remembered("\\\\nas\\games"));
    CHECK(shares.PasswordKept("smb://nas/games"));

    CHECK(shares.IsRemote("smb://nas/games/mkw.iso"));
    CHECK_FALSE(shares.IsRemote("smb://other/games"));
    const auto listing = shares.ListRemote("smb://nas/games");
    REQUIRE(listing);
    REQUIRE(listing->entries.size() == 2);
    CHECK(listing->entries[1].path == "smb://nas/games/mkw.iso");
    CHECK(remote.last_login.user == "alice");
    CHECK(shares.KindRemote("smb://nas/games/mkw.iso") == 0);
    const fs::path copy = dir / "mkw.iso";
    CHECK(shares.CopyRemote("smb://nas/games/mkw.iso", copy, nullptr).error == ShareError::None);
    CHECK(ReadAll(copy) == "mkw.iso");
    CHECK(shares.CopyRemote("smb://nas/games/mkw.iso", dir / "no", [](uint64_t, uint64_t) { return false; }).cancelled);

    // the form for it again: the user, never the password
    const auto again = shares.FormFor("smb://nas/games");
    REQUIRE(again);
    CHECK(again->auth);
    CHECK(again->user == "alice");
    CHECK(again->password.empty());

    // the form left the password empty: the kept one is used
    ShareForm edit = *again;
    edit.folder = "";
    CHECK(shares.Open(edit).status == ShareResult::Ok);
    CHECK(fake->last_login.password == "hunter2-secret");

    // remember off: forgotten
    edit.remember = false;
    CHECK(shares.Open(edit).status == ShareResult::Ok);
    CHECK_FALSE(shares.Remembered("smb://nas/games"));

    // a server alone lists its shares; they are addresses the explorer connects to
    ShareForm server;
    server.server = "nas";
    const ShareResult s = shares.Open(server);
    CHECK(s.status == ShareResult::Ok);
    const auto names = shares.ListServer(s.path);
    REQUIRE(names);
    CHECK(names->entries.size() == 2);
}

TEST_CASE("shares: a refused login and an unknown password ask for the form") {
    using infinity::ui::NetworkShares;
    using infinity::ui::ShareResult;
    const fs::path dir = TempDir("refused");
    NetworkShares shares(dir / "shares.txt", std::make_unique<SessionSecrets>(),
                         std::make_unique<FakeClient>(ShareOpened{ShareError::WrongLogin, "", false, ""}), nullptr);
    ShareForm f;
    f.server = "nas", f.share = "games", f.auth = true, f.user = "alice", f.password = "nope";
    CHECK(shares.Open(f).status == ShareResult::WrongLogin);
    CHECK_FALSE(shares.Remembered("smb://nas/games")); // only a share that opened is remembered
    CHECK(shares.OpenKnown("smb://bob@nas/games").status == ShareResult::NeedsLogin); // whose password is not known
}

#if !defined(_WIN32)
// One real share, with the built-in client: INFINITY_SMB_SHARE="smb://[domain;]user:password@server/share[/folder]"
// (a user without a password: guest). It must open and list; what it holds is printed.
TEST_CASE("shares: libsmb2 opens a given share") {
    const char *url = std::getenv("INFINITY_SMB_SHARE");
    if (!url || !*url) return;
    std::string password;
    const auto parsed = ParseShareAddress(url, &password);
    REQUIRE(parsed);
    ShareLogin login;
    login.domain = parsed->domain, login.user = parsed->user, login.password = password;
    Smb2Client c;
    const ShareOpened open = c.Open(*parsed, login);
    CHECK_MESSAGE(open.error == ShareError::None, open.detail);
    const RemoteListing l = c.List(*parsed, login);
    CHECK_MESSAGE(l.error == ShareError::None, l.detail);
    std::string names;
    for (size_t i = 0; i < l.entries.size() && i < 12; ++i) names += (i ? ", " : "") + l.entries[i].name;
    MESSAGE(parsed->share << ": " << l.entries.size() << " entries: " << names);
    CHECK_FALSE(l.entries.empty());
}

// A real server, with the built-in client: INFINITY_SMB_TEST=host (a Samba with a guest share "public" holding
// hello.txt, and a share "private" for user "tester", password "tester-pw", holding dir/big.bin and dir/small.txt).
TEST_CASE("shares: libsmb2 against a real Samba") {
    const char *host = std::getenv("INFINITY_SMB_TEST");
    if (!host || !*host) return;
    Smb2Client c;
    const auto parsed = ParseShareAddress(host, nullptr, true); // "127.0.0.1:4450"
    REQUIRE(parsed);
    ShareAddress server = *parsed;
    const ServerShares list = c.Shares(server, {});
    CHECK(list.error == ShareError::None);
    MESSAGE("shares: " << list.names.size() << " " << list.detail);
    CHECK(std::find(list.names.begin(), list.names.end(), "public") != list.names.end());

    ShareAddress pub = server;
    pub.share = "public";
    const ShareOpened open = c.Open(pub, {});
    CHECK_MESSAGE(open.error == ShareError::None, open.detail);
    CHECK(open.remote);
    const RemoteListing l = c.List(pub, {});
    CHECK_MESSAGE(l.error == ShareError::None, l.detail);
    bool hello = false;
    for (const RemoteEntry &e : l.entries) hello = hello || e.name == "hello.txt";
    CHECK(hello);
    const fs::path dir = TempDir("smb2");
    ShareAddress file = pub;
    file.folder = "hello.txt";
    CHECK(c.Kind(file, {}) == 0);
    CHECK(c.Copy(file, {}, dir / "hello.txt", nullptr).error == ShareError::None);
    CHECK(ReadAll(dir / "hello.txt").starts_with("hello"));

    ShareAddress priv = server;
    priv.share = "private";
    CHECK(c.Open(priv, {}).error == ShareError::NeedsLogin);
    ShareLogin bad;
    bad.user = "tester", bad.password = "wrong";
    CHECK(c.Open(priv, bad).error == ShareError::WrongLogin);
    ShareLogin good;
    good.user = "tester", good.password = "tester-pw";
    CHECK(c.Open(priv, good).error == ShareError::None);
    ShareAddress folder = priv;
    folder.folder = "dir";
    uint64_t seen = 0, whole = 0;
    const RemoteCopy copied = c.Copy(folder, good, dir / "dir", [&](uint64_t d, uint64_t t) { return seen = d, whole = t, true; });
    CHECK_MESSAGE(copied.error == ShareError::None, copied.detail);
    CHECK(seen == whole);
    CHECK(fs::file_size(dir / "dir" / "big.bin") + fs::file_size(dir / "dir" / "small.txt") == whole);
    const RemoteCopy cancelled = c.Copy(folder, good, dir / "dir2", [](uint64_t d, uint64_t) { return d == 0; });
    CHECK(cancelled.cancelled);
    CHECK_FALSE(fs::exists(dir / "dir2"));
    ShareAddress missing = priv;
    missing.share = "nothere";
    CHECK(c.Open(missing, good).error == ShareError::NoShare);
    const ShareOpened late = c.Open(ShareAddress{"192.0.2.1", "x", "", "", "", 0}, {}); // TEST-NET-1: nothing answers
    CHECK_MESSAGE((late.error == ShareError::TimedOut || late.error == ShareError::Unreachable), static_cast<int>(late.error) << " " << late.detail);
}
#endif
