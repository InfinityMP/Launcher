#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "core/identity/Friends.h"
#include "core/identity/NewInvitations.h"
#include "core/identity/FriendsAnswer.h"
#include "core/online/Untrusted.h"

using namespace infinity::core::identity;

namespace {

class FakeApi final : public IIdentityApi {
  public:
    std::mutex m;
    int sign_ins = 0;
    std::vector<bool> began;         // each session: quiet or not
    std::vector<std::string> ended;  // and the tokens of those that were ended
    bool expire_next = false;        // the next Friends answers 401 once
    ApiStatus refuse_sign_in;        // StartPresence answers it when set
    std::vector<std::pair<FriendAction, std::string>> acts;
    std::string refuse_code;         // ActOnFriend refuses with it
    std::string called;              // what the provider calls the player by now ("": as they sign in)
    // the keys that only play: how the provider answers (404: it makes none), those it has, those it made
    int play_keys_status = 200;
    std::vector<std::string> play_keys, made;
    std::vector<std::string> signed_in_with;
    std::vector<Invitation> invitations;
    int asked_invitations = 0;
    bool invitations_fail = false;

    const std::string &Origin() const override { return origin_; }
    ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &) override { return {}; }
    ApiResult<SignInProgress> PollDiscordSignIn(const std::string &) override { return {}; }
    ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &, const std::string &) override { return {}; }
    ApiResult<Presence> StartPresence(const std::string &name, const std::string &secret, bool quiet) override {
        const std::lock_guard lock(m);
        began.push_back(quiet);
        signed_in_with.push_back(secret);
        ++sign_ins;
        ApiResult<Presence> r;
        if (refuse_sign_in.status) return r.status = refuse_sign_in, r;
        r.status.status = 200;
        r.value.token = "token-" + std::to_string(sign_ins), r.value.name = called.empty() ? name : called;
        return r;
    }
    ApiResult<PrivacyPolicy> Privacy() override {
        ApiResult<PrivacyPolicy> r;
        r.status.status = 200;
        r.value.text = "policy", r.value.version = "v1";
        return r;
    }
    ApiStatus AcceptPrivacy(const std::string &, const std::string &) override {
        ApiStatus s;
        s.status = 204;
        return s;
    }
    ApiResult<std::string> IdentityToken(const std::string &, const std::string &) override {
        ApiResult<std::string> r;
        r.status.status = 200;
        r.value = "nplnid1.x.y";
        return r;
    }
    ApiResult<std::vector<std::string>> PlayKeys(const std::string &) override {
        const std::lock_guard lock(m);
        ApiResult<std::vector<std::string>> r;
        r.status.status = play_keys_status;
        if (r.status.Ok()) r.value = play_keys;
        return r;
    }
    ApiResult<std::string> MakePlayKey(const std::string &) override {
        const std::lock_guard lock(m);
        ApiResult<std::string> r;
        r.status.status = 201;
        r.value = "d.0000000" + std::to_string(made.size() + 1) + ".aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        made.push_back(r.value), play_keys.push_back(r.value.substr(2, 8));
        return r;
    }
    ApiStatus EndPresence(const std::string &token) override {
        const std::lock_guard lock(m);
        ended.push_back(token);
        ApiStatus s;
        s.status = 204;
        return s;
    }
    ApiResult<PlayerCard> Player(const std::string &, const std::string &) override { return {}; }
    ApiStatus SetFriendsVisibility(const std::string &, const std::string &) override { return {}; }
    ApiResult<FriendList> Friends(const std::string &, const std::string &since) override {
        if (!since.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(20)); // a long poll, shortened
        const std::lock_guard lock(m);
        ApiResult<FriendList> r;
        if (expire_next) {
            expire_next = false;
            r.status.status = 401;
            return r;
        }
        r.status.status = 200;
        using S = FriendEntry::State;
        r.value.friends = {{"zed", S::Online, "", "", ""}, {"amy", S::Offline, "", "", ""}, {"Bob", S::Playing, "mkw", "Mario Kart World", ""},
                           {"cal", S::Online, "", "", ""}};
        r.value.incoming = {{"dan", S::Offline, "", "", ""}};
        r.value.cursor = "1";
        r.value.invited = !invitations.empty();
        return r;
    }
    ApiResult<std::vector<Invitation>> Invitations(const std::string &) override {
        const std::lock_guard lock(m);
        ++asked_invitations;
        ApiResult<std::vector<Invitation>> r;
        r.status.status = invitations_fail ? 503 : 200;
        if (!invitations_fail) r.value = invitations;
        return r;
    }
    ApiStatus ActOnFriend(const std::string &, FriendAction action, const std::string &name) override {
        const std::lock_guard lock(m);
        acts.emplace_back(action, name);
        ApiStatus s;
        s.status = refuse_code.empty() ? 204 : 404;
        s.code = refuse_code;
        return s;
    }

  private:
    std::string origin_ = "https://id.test";
};

class FakeStore final : public IAccountStore {
  public:
    Read Load(const std::string &, Account *out) override {
        out->name = "me";
        out->secret = "d.00000000.00000000000000000000000000000000";
        return Read::Found;
    }
    bool Save(const std::string &, const Account &) override { return true; }
    bool Remove(const std::string &, const std::string &) override { return true; }
};

class FakeSignIn final : public ISignIn {
  public:
    std::atomic<bool> signed_in{true};
    SignInSnapshot Snapshot() const override {
        SignInSnapshot s;
        s.phase = signed_in ? SignInSnapshot::Phase::SignedIn : SignInSnapshot::Phase::SignedOut;
        return s;
    }
    void BeginDiscord() override {}
    void ChooseGamertag(const std::string &) override {}
    void Cancel() override {}
    void SignOut() override {}
    void Lost(const std::string &why) override {
        lost = why;
        signed_in = false;
    }
    void Renamed(const std::string &name) override {
        const std::lock_guard lock(m);
        renamed = name;
    }
    std::string RenamedTo() {
        const std::lock_guard lock(m);
        return renamed;
    }
    std::mutex m;
    std::string renamed;
    std::string lost;
};

template <typename F> bool WaitFor(F condition) {
    for (int i = 0; i < 300; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

} // namespace

TEST_CASE("friends: playing first, then online, then offline, each by name") {
    using S = FriendEntry::State;
    std::vector<FriendEntry> f = {{"zed", S::Online, "", "", ""}, {"amy", S::Offline, "", "", ""}, {"Bob", S::Playing, "", "", ""},
                                  {"cal", S::Online, "", "", ""}};
    FriendsService::Sort(f);
    CHECK(f[0].name == "Bob");
    CHECK(f[1].name == "cal");
    CHECK(f[2].name == "zed");
    CHECK(f[3].name == "amy");
}

TEST_CASE("friends: signed in, the list comes, an expired presence signs in again, actions go through") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    {
        FriendsService friends(api, store, signin);
        friends.Start();
        REQUIRE(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
        const auto s = friends.Snapshot();
        REQUIRE(s.friends.size() == 4);
        CHECK(s.friends[0].game_name == "Mario Kart World");
        CHECK(s.incoming.at(0).name == "dan");

        {
            const std::lock_guard lock(api->m);
            api->expire_next = true;
        }
        CHECK(WaitFor([&] {
            const std::lock_guard lock(api->m);
            return api->sign_ins >= 2;
        }));

        friends.Accept("dan");
        CHECK(WaitFor([&] {
            const std::lock_guard lock(api->m);
            return api->acts.size() == 1;
        }));
        CHECK(WaitFor([&] { return friends.Snapshot().acted == 1; })); // ended, and said so
        CHECK(friends.Snapshot().error_code.empty());
        {
            const std::lock_guard lock(api->m);
            CHECK(api->acts[0].first == IIdentityApi::FriendAction::Accept);
            api->refuse_code = "NAME_NOT_FOUND";
        }
        friends.Request("nobody");
        CHECK(WaitFor([&] { return friends.Snapshot().acted == 2; }));
        CHECK(friends.Snapshot().error_code == "NAME_NOT_FOUND");

        signin.signed_in = false;
        CHECK(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Off; }));
        CHECK(friends.Snapshot().friends.empty());
    }
    // the service is gone; its threads end on their own and hold only the shared api
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

TEST_CASE("friends: a gamertag deleted elsewhere signs out, saying so; a route answering 404 alone keeps trying") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    api->refuse_sign_in.status = 404; // no code: a route missing, not the account
    {
        FriendsService friends(api, store, signin);
        friends.Start();
        REQUIRE(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Offline; }));
        CHECK(signin.signed_in);
    }
    {
        const std::lock_guard lock(api->m);
        api->refuse_sign_in.code = "PROFILE_NOT_FOUND";
    }
    FriendsService friends(api, store, signin);
    friends.Start();
    REQUIRE(WaitFor([&] { return !signin.signed_in; }));
    CHECK(signin.lost == "ACCOUNT_GONE");
    CHECK(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Off; }));
}

TEST_CASE("friends: renamed elsewhere, the player stays signed in under the new gamertag") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    api->called = "me-again";
    FriendsService friends(api, store, signin);
    friends.Start();
    REQUIRE(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
    CHECK(signin.RenamedTo() == "me-again");
    CHECK(signin.signed_in);
}

TEST_CASE("friends: signed in, the games get a key that only plays, and keep one the provider knows") {
    struct Shared final : IAccountStore {
        std::mutex m;
        Account kept{"me", "d.ffffffff.ffffffffffffffffffffffffffffffff", true, true, "v1", ""};
        Read Load(const std::string &, Account *out) override { const std::lock_guard lock(m); return *out = kept, Read::Found; }
        bool Save(const std::string &, const Account &a) override { const std::lock_guard lock(m); return kept = a, true; }
        bool Remove(const std::string &, const std::string &) override { return true; }
        std::string Secret() { const std::lock_guard lock(m); return kept.secret; }
    } shared;
    const std::string own_key = shared.kept.secret;
    infinity::core::shares::SessionSecrets own;
    LauncherAccountStore store(shared, own);
    auto api = std::make_shared<FakeApi>();
    FakeSignIn signin;
    const auto run = [&](auto &&until) {
        FriendsService friends(api, store, signin, &store);
        friends.Start();
        const bool there = WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Online; });
        return there && WaitFor(until);
    };
    const auto made = [&] {
        const std::lock_guard lock(api->m);
        return api->made;
    };
    REQUIRE(run([&] { return made().size() == 1 && shared.Secret() == made()[0]; }));
    // the next start signs in with the player's own, and makes no other
    REQUIRE(run([&] { return true; }));
    CHECK(made().size() == 1);
    {
        const std::lock_guard lock(api->m);
        CHECK(api->signed_in_with == std::vector{own_key, own_key});
        api->play_keys.clear(); // the provider was restored from a backup older than the key
    }
    REQUIRE(run([&] { return made().size() == 2 && shared.Secret() == made()[1]; }));
    {
        const std::lock_guard lock(api->m);
        api->play_keys_status = 503; // no answer to go by: nothing changes
    }
    REQUIRE(run([&] { return true; }));
    CHECK(shared.Secret() == made()[1]);
    {
        const std::lock_guard lock(api->m);
        api->play_keys_status = 404; // a provider from before them: the games as they were
    }
    REQUIRE(run([&] { return shared.Secret() == own_key; }));
    CHECK(made().size() == 2);
}

TEST_CASE("friends: an invitation shows while it waits, and is asked about only then") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    const auto change = [&](auto what) {
        const std::lock_guard lock(api->m);
        what();
        return api->asked_invitations;
    };
    FriendsService friends(api, store, signin);
    friends.Start();
    REQUIRE(WaitFor([&] { return friends.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
    CHECK(change([&] { api->invitations = {{"Bob", "mkw", "Mario Kart World", 5}}; }) == 0);
    REQUIRE(WaitFor([&] { return friends.Snapshot().invitations.size() == 1; }));
    CHECK(friends.Snapshot().invitations[0].from == "Bob");
    // one unanswered question takes nothing away
    const int before = change([&] { api->invitations_fail = true; });
    REQUIRE(WaitFor([&] { return change([] {}) >= before + 3; }));
    CHECK(friends.Snapshot().invitations.size() == 1);
    change([&] { api->invitations.clear(); });
    CHECK(WaitFor([&] { return friends.Snapshot().invitations.empty(); }));
}

TEST_CASE("friends: waiting invitations read, and nothing in them trusted") {
    const auto list = ParseInvitations(R"({"invites":[
        {"from":"Ana","game":"starfoxmp","gameName":"Star Fox","at":1766448000000},
        {"from":"Ana","game":"unnamed-game","gameName":null,"at":2},
        {"from":"<b>","game":"starfoxmp","at":3},{"from":"Bia","game":"../x","at":4},{"from":"Bia"},7]})");
    REQUIRE(list.size() == 2);
    CHECK(list[0].from == "Ana");
    CHECK(list[0].game == "starfoxmp");
    CHECK(list[0].game_name == "Star Fox");
    CHECK(list[0].at == 1766448000000);
    CHECK(list[1].game_name.empty());
    CHECK(ParseInvitations("<html>").empty());
    CHECK(ParseFriends(R"({"friends":[],"cursor":1,"invited":1766448000000})")->invited);
    CHECK_FALSE(ParseFriends(R"({"friends":[],"cursor":1})")->invited);
}

TEST_CASE("friends: the provider's answer read, and where a friend can be followed") {
    const auto list = ParseFriends(R"({"cursor":17,"myAvatarUrl":"https://cdn.discordapp.com/avatars/1/a.png?size=64","friends":[
      {"name":"Ann","state":"playing","game":"metroidcoop","gameName":"Metroid\u0007 Dread","server":"https://k7q2-m9xd.code.infinity.invalid","joinable":true,
       "avatarUrl":"https://cdn.discordapp.com/avatars/2/b.png"},
      {"name":"Bob","state":"playing","game":"testgame","server":"https://play.example.net:7000/","joinable":true,"avatarUrl":"https://evil.example/x.png"},
      {"name":"Cid","state":"playing","game":"testgame","server":"https://nowhere.infinity.invalid","joinable":true},
      {"name":"Dan","state":"playing","game":"testgame","server":"https://k7q2-m9xd.code.infinity.invalid","joinable":false},
      {"name":"Eve","state":"playing","game":"Not A Game","server":"https://play.example.net","joinable":true},
      {"name":"x","state":"online"},{"name":"a \"b\"","state":"online"},{"name":"Fay","state":"online"}],
      "incoming":[{"name":"Gil","since":1}],"outgoing":[{"name":"Hal","since":2}]})");
    REQUIRE(list);
    CHECK(list->cursor == "17");
    CHECK(list->my_avatar_url == "https://cdn.discordapp.com/avatars/1/a.png?size=64");
    REQUIRE(list->friends.size() == 6);
    const FriendEntry &ann = list->friends[0];
    CHECK(ann.state == FriendEntry::State::Playing);
    CHECK(ann.game_name == "Metroid Dread");
    CHECK(ann.place == "K7Q2-M9XD");
    CHECK(ann.avatar_url == "https://cdn.discordapp.com/avatars/2/b.png");
    CHECK(list->friends[1].place == "https://play.example.net:7000");
    CHECK(list->friends[1].avatar_url.empty());
    for (size_t i : {2u, 3u, 4u, 5u}) CHECK_MESSAGE(list->friends[i].place.empty(), list->friends[i].name);
    CHECK(list->friends[4].game.empty());
    CHECK(list->friends[5].state == FriendEntry::State::Online);
    CHECK(list->incoming.at(0).name == "Gil");
    CHECK(list->outgoing.at(0).name == "Hal");

    CHECK(ParseFriends(R"({"friends":[],"cursor":"a1.b-2"})")->cursor == "a1.b-2");
    CHECK(ParseFriends(R"({"friends":[],"cursor":"1&x=2"})")->cursor.empty());
    CHECK_FALSE(ParseFriends("<html>"));
    CHECK_FALSE(ParseFriends(R"({"error":{"code":"X"}})"));
}

TEST_CASE("friends: what a friend does, and what an invitation is for, whole or not at all") {
    const auto list = ParseFriends(R"({"cursor":1,"friends":[
      {"name":"Ann","state":"playing","game":"raiders","detail":{"key":"crew","params":{"members":2,"of":4}}},
      {"name":"Bob","state":"playing","game":"raiders","detail":{"key":"raid"}},
      {"name":"Cid","state":"online","detail":{"key":"raid"}},
      {"name":"Dan","state":"playing","game":"raiders","detail":{"key":"Raid!"}},
      {"name":"Eve","state":"playing","game":"raiders","detail":{"key":"raid","params":{"of":10000}}},
      {"name":"Fay","state":"playing","game":"raiders","detail":{"key":"raid","params":{"player":1}}},
      {"name":"Gil","state":"playing","game":"raiders","detail":{"key":"raid","params":{"a":1,"b":2,"c":3,"d":4,"e":5}}},
      {"name":"Hal","state":"playing","game":"raiders","detail":{"key":"raid","params":{"of":"four"}}},
      {"name":"Ida","state":"playing","game":"raiders","detail":"raid"}]})");
    REQUIRE(list);
    REQUIRE(list->friends.size() == 9);
    CHECK(list->friends[0].detail == Saying{"crew", {{"members", 2}, {"of", 4}}});
    CHECK(list->friends[1].detail == Saying{"raid", {}});
    for (size_t i = 2; i < 9; ++i) CHECK_MESSAGE(list->friends[i].detail == Saying{}, list->friends[i].name);
    const auto calls = ParseInvitations(R"({"invites":[{"from":"Ann","game":"raiders","at":2,"say":{"key":"rescue"}},{"from":"Bob","game":"raiders","at":1,"say":{"key":""}}]})");
    REQUIRE(calls.size() == 2);
    CHECK(calls[0].say.key == "rescue");
    CHECK(calls[1].say == Saying{});
}

TEST_CASE("friends: an invitation is told once, again when it is sent again, and later when nobody took it") {
    NewInvitations fresh;
    const Invitation first{"Marina", "kartmp", "Kart", 100, {}}, second{"Pearl", "kartmp", "Kart", 200, {}};
    CHECK(fresh.Take({}).empty());
    REQUIRE(fresh.Take({first}).size() == 1);
    CHECK(fresh.Take({first}).empty());
    const auto more = fresh.Take({second, first});
    REQUIRE(more.size() == 1);
    CHECK(more[0].from == "Pearl");
    Invitation again = first;
    again.at = 300;
    REQUIRE(fresh.Take({again, second}).size() == 1);
    CHECK(fresh.Take({second}).empty()); // the last one answered: nothing new in what is left
    NewInvitations held; // while the player played, nobody asked
    CHECK(held.Take({again, second}).size() == 2);
}

TEST_CASE("friends: a game's words for it, only when they can be said whole") {
    using infinity::core::i18n::LangCatalog;
    const LangCatalog texts = LangCatalog::Parse("activity.crew = Crew room ({members}/{of})\nnotice.rescue = {player} needs you, {player}!\nactivity.odd = 100% {\n"
                                                 "activity.two = one\\ntwo\nactivity.long = " + std::string(101, 'x') + "\nactivity.wide = " + [] {
                                                     std::string s;
                                                     for (int i = 0; i < 100; ++i) s += "レ";
                                                     return s;
                                                 }());
    CHECK(WordsOf(&texts, "activity", {"crew", {{"members", 2}, {"of", 4}}}, "Ann") == "Crew room (2/4)");
    CHECK(WordsOf(&texts, "activity", {"crew", {{"members", 2}}}, "Ann").empty()); // a number that was not sent
    CHECK(WordsOf(&texts, "notice", {"rescue", {}}, "Ann") == "Ann needs you, Ann!");
    CHECK(WordsOf(&texts, "activity", {"rescue", {}}, "Ann").empty()); // of the other kind
    CHECK(WordsOf(&texts, "activity", {"odd", {}}, "Ann") == "100% {");
    CHECK(WordsOf(&texts, "activity", {"two", {}}, "Ann").empty());
    CHECK(WordsOf(&texts, "activity", {"long", {}}, "Ann").empty());
    CHECK(WordsOf(&texts, "activity", {"wide", {}}, "Ann").size() == 300); // letters, not bytes
    CHECK(WordsOf(&texts, "activity", {}, "Ann").empty());
    CHECK(WordsOf(nullptr, "activity", {"crew", {}}, "Ann").empty());
}

TEST_CASE("places: only what may be handed to a game") {
    using infinity::core::online::IsPlace;
    using infinity::core::online::PlaceAt;
    for (const char *good : {"K7Q2-M9XD", "-aB_9", "https://play.example.net:7000", "http://127.0.0.1:7000/path", "https://[::1]:7000"}) CHECK_MESSAGE(IsPlace(good), good);
    for (const char *bad : {"", "a b", "K7Q2;rm", "javascript://x", "https://", "https:///x", "https://a.b/\"x", "https://a.b/{data}", "https://x.code.infinity.invalid"})
        CHECK_FALSE_MESSAGE(IsPlace(bad), bad);
    CHECK_FALSE(IsPlace(std::string(65, 'A')));
    CHECK_FALSE(IsPlace("https://" + std::string(200, 'a')));
    CHECK(PlaceAt("https://k7q2-m9xd.code.infinity.invalid") == "K7Q2-M9XD");
    CHECK(PlaceAt("https://k7q2.code.infinity.invalid").empty());
    CHECK(PlaceAt("K7Q2-M9XD").empty()); // no address
}

TEST_CASE("friends: without its window the launcher has a quiet session, begun before the usual one ends, and back") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    FriendsService service(api, store, signin);
    service.Start();
    REQUIRE(WaitFor([&] { return service.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
    const auto sessions = [&](size_t began, size_t ended) {
        return WaitFor([&] {
            const std::lock_guard lock(api->m);
            return api->began.size() == began && api->ended.size() == ended;
        });
    };
    service.Quiet(true);
    service.Quiet(true); // said each frame
    REQUIRE(sessions(2, 1));
    CHECK((api->began == std::vector<bool>{false, true} && api->ended == std::vector<std::string>{"token-1"}));
    CHECK(service.IdentityToken("https://a.example").status.Ok());
    service.Quiet(false);
    REQUIRE(sessions(3, 2));
    CHECK((!api->began.back() && api->ended.back() == "token-2"));
    CHECK(service.Snapshot().phase == FriendsSnapshot::Phase::Online);
}

TEST_CASE("friends: started in the tray, the first session is quiet already") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    FriendsService service(api, store, signin);
    service.Quiet(true);
    service.Start();
    REQUIRE(WaitFor([&] { return service.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
    const std::lock_guard lock(api->m);
    CHECK((api->began == std::vector<bool>{true} && api->ended.empty()));
}
TEST_CASE("friends: a session that cannot be changed for the other kind goes on, and is changed later") {
    auto api = std::make_shared<FakeApi>();
    FakeStore store;
    FakeSignIn signin;
    FriendsService service(api, store, signin);
    service.Start();
    REQUIRE(WaitFor([&] { return service.Snapshot().phase == FriendsSnapshot::Phase::Online; }));
    {
        const std::lock_guard lock(api->m);
        api->refuse_sign_in.status = 429, api->refuse_sign_in.code = "RATE_LIMITED";
    }
    service.Quiet(true);
    REQUIRE(WaitFor([&] {
        const std::lock_guard lock(api->m);
        return api->began.size() >= 2;
    }));
    CHECK(service.IdentityToken("https://a.example").status.Ok()); // the old one still answers
    {
        const std::lock_guard lock(api->m);
        CHECK(api->ended.empty());
        api->refuse_sign_in = {};
    }
    REQUIRE(WaitFor([&] {
        const std::lock_guard lock(api->m);
        return api->ended.size() == 1;
    }));
    const std::lock_guard lock(api->m);
    CHECK((api->ended.front() == "token-1" && api->began.back()));
}