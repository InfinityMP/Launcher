#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "core/identity/LauncherAccounts.h"

using namespace infinity::core;
using namespace infinity::core::identity;
namespace fs = std::filesystem;
using Read = IAccountStore::Read;

namespace {

const std::string kOrigin = "https://id.example.net";
const std::string kOwn = "d.0a1b2c3d.00112233445566778899aabbccddeeff", kPlays = "d.11111111.11111111111111111111111111111111",
                  kPlaysNext = "d.22222222.22222222222222222222222222222222", kOther = "d.33333333.33333333333333333333333333333333";

Account Ana(const std::string &secret) { return {"Ana", secret, true, true, "v1", ""}; }

// The shared store as a game sees it; full: it can't be written.
struct Shared final : IAccountStore {
    std::map<std::string, Account> kept;
    std::string signed_out;
    bool full = false;
    Read Load(const std::string &origin, Account *out) override {
        const auto it = kept.find(origin);
        *out = it == kept.end() ? Account{} : it->second;
        if (it != kept.end()) return Read::Found;
        out->signed_out = signed_out;
        return Read::None;
    }
    bool Save(const std::string &origin, const Account &a) override { return !full && (kept[origin] = a, true); }
    bool Remove(const std::string &origin, const std::string &) override { return !full && (kept.erase(origin), true); }
};

struct Stores {
    Shared shared;
    shares::SessionSecrets own;
    LauncherAccountStore store{shared, own};
    Stores() { store.Save(kOrigin, Ana(kOwn)); }
    std::string Games() { return shared.kept[kOrigin].secret; }
    std::string Launcher() {
        Account a;
        return store.Load(kOrigin, &a) == Read::Found ? a.secret : "";
    }
};

} // namespace

TEST_CASE("accounts: the games get the key that only plays, the launcher keeps the player's own") {
    Stores s;
    CHECK(s.Games() == kOwn);
    CHECK(s.store.GamesKey(kOrigin).empty());
    REQUIRE(s.store.GiveGames(kOrigin, kOwn, kPlays));
    CHECK(s.Games() == kPlays);
    CHECK(s.Launcher() == kOwn);
    CHECK(s.store.GamesKey(kOrigin) == kPlays);
    // the consent changes: nothing of the keys does
    Account a;
    s.store.Load(kOrigin, &a);
    a.privacy_version = "v2";
    REQUIRE(s.store.Save(kOrigin, a));
    CHECK(s.shared.kept[kOrigin].privacy_version == "v2");
    CHECK(s.Games() == kPlays);
    // a new key for the games, then the player's own again
    REQUIRE(s.store.GiveGames(kOrigin, kOwn, kPlaysNext));
    CHECK(s.Games() == kPlaysNext);
    CHECK(s.Launcher() == kOwn);
    REQUIRE(s.store.GiveOwn(kOrigin));
    CHECK(s.Games() == kOwn);
    CHECK_FALSE(s.store.GiveOwn(kOrigin));
}

TEST_CASE("accounts: a shared store that can't be written loses nobody's key") {
    Stores s;
    s.shared.full = true;
    CHECK_FALSE(s.store.GiveGames(kOrigin, kOwn, kPlays));
    CHECK(s.Launcher() == kOwn);
    s.shared.full = false;
    REQUIRE(s.store.GiveGames(kOrigin, kOwn, kPlays));
    s.shared.full = true;
    CHECK_FALSE(s.store.GiveGames(kOrigin, kOwn, kPlaysNext));
    CHECK_FALSE(s.store.GiveOwn(kOrigin));
    CHECK(s.Games() == kPlays);
    CHECK(s.Launcher() == kOwn);
    CHECK_FALSE(s.store.Remove(kOrigin, "Ana"));
    CHECK(s.Launcher() == kOwn);
}

TEST_CASE("accounts: who is signed in is the shared store's word") {
    Stores s;
    s.store.GiveGames(kOrigin, kOwn, kPlays);
    // a game signed in anew, as the same player: its key is the player's own from now on
    s.shared.kept[kOrigin] = Ana(kOther);
    CHECK(s.Launcher() == kOther);
    CHECK(s.store.GamesKey(kOrigin).empty());
    CHECK_FALSE(s.store.GiveGames(kOrigin, kOwn, kPlaysNext)); // made for the sign-in before
    CHECK(s.Games() == kOther);
    REQUIRE(s.store.GiveGames(kOrigin, kOther, kPlaysNext));
    CHECK(s.Launcher() == kOther);
    // as another player
    s.shared.kept[kOrigin] = {"Bia", kOwn, true, false, "", ""};
    CHECK(s.Launcher() == kOwn);
    CHECK(s.store.GamesKey(kOrigin).empty());
    // signed out in a game: the player's own key goes too
    s.shared.kept.clear(), s.shared.signed_out = "Bia";
    CHECK(s.Launcher().empty());
    CHECK_FALSE(s.own.Get(kOrigin));
}

TEST_CASE("accounts: signed out in the launcher, or signed in as someone else, nothing of the old account stays") {
    Stores s;
    s.store.GiveGames(kOrigin, kOwn, kPlays);
    REQUIRE(s.store.Remove(kOrigin, "Ana"));
    CHECK(s.shared.kept.empty());
    CHECK_FALSE(s.own.Get(kOrigin));
    s.store.Save(kOrigin, Ana(kOwn)), s.store.GiveGames(kOrigin, kOwn, kPlays);
    REQUIRE(s.store.Save(kOrigin, {"Bia", kOther, true, false, "", ""}));
    CHECK(s.Games() == kOther);
    CHECK_FALSE(s.own.Get(kOrigin));
}

TEST_CASE("accounts: a renamed player keeps both keys") {
    Stores s;
    s.store.GiveGames(kOrigin, kOwn, kPlays);
    Account a;
    s.store.Load(kOrigin, &a);
    a.name = "Anna";
    REQUIRE(s.store.Save(kOrigin, a));
    CHECK(s.shared.kept[kOrigin].name == "Anna");
    CHECK(s.Games() == kPlays);
    CHECK(s.Launcher() == kOwn);
    // a PIN may be another player's too: the games get a new key for it
    Stores p;
    p.store.Save(kOrigin, Ana("123456"));
    REQUIRE(p.store.GiveGames(kOrigin, "123456", kPlays));
    REQUIRE(p.store.Save(kOrigin, {"Bia", "123456", true, false, "", ""}));
    CHECK(p.Games() == "123456");
    CHECK(p.store.GamesKey(kOrigin).empty());
}

TEST_CASE("accounts: a PIN the player knows stays in the games, one they were never shown does not") {
    Stores s;
    s.shared.kept[kOrigin] = Ana("123456");
    s.shared.kept[kOrigin].discord = false;
    CHECK_FALSE(s.store.GiveGames(kOrigin, "123456", kPlays));
    CHECK(s.Games() == "123456");
    CHECK(s.Launcher() == "123456");
    s.shared.kept[kOrigin].discord = true; // a gamertag made through Discord
    CHECK_FALSE(s.store.GiveGames(kOrigin, "123456", "654321"));
    REQUIRE(s.store.GiveGames(kOrigin, "123456", kPlays));
    CHECK(s.Games() == kPlays);
    CHECK(s.Launcher() == "123456");
    REQUIRE(s.store.GiveOwn(kOrigin));
    CHECK(s.Games() == "123456");
}

TEST_CASE("accounts: what a key looks like") {
    CHECK(IsDeviceKey(kOwn));
    CHECK(DeviceKeyId(kOwn) == "0a1b2c3d");
    for (const char *no : {"", "123456", "d.key", "d.0A1b2c3d.00112233445566778899aabbccddeeff", "d.0a1b2c3d-00112233445566778899aabbccddeeff",
                           "d.0a1b2c3d.00112233445566778899aabbccddeeff0"})
        CHECK_FALSE_MESSAGE(IsDeviceKey(no), no);
}

TEST_CASE("accounts: on disk, the file the games share never holds the player's own key") {
    const fs::path dir = fs::temp_directory_path() / "infinity-launcher-accounts-test";
    fs::remove_all(dir);
    {
        LauncherAccounts accounts(dir.string());
        REQUIRE(accounts.store.Save(kOrigin, Ana(kOwn)));
        REQUIRE(accounts.store.GiveGames(kOrigin, kOwn, kPlays));
    }
    LauncherAccounts again(dir.string());
    Account game, launcher;
    REQUIRE(again.shared.Load(kOrigin, &game) == Read::Found);
    CHECK(game.secret == kPlays);
    REQUIRE(again.store.Load(kOrigin, &launcher) == Read::Found);
    CHECK(launcher.secret == kOwn);
    int files = 0;
    for (const auto &e : fs::directory_iterator(dir / "launcher")) {
        ++files;
#if defined(_WIN32)
        std::ifstream in(e.path(), std::ios::binary); // protected for this Windows user
        CHECK(std::string(std::istreambuf_iterator<char>(in), {}).find(kOwn.substr(11)) == std::string::npos);
#else
        CHECK((fs::status(e.path()).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
    }
    CHECK(files == 1);
    REQUIRE(again.store.Remove(kOrigin, "Ana"));
    CHECK(fs::is_empty(dir / "launcher"));
    fs::remove_all(dir);
}
