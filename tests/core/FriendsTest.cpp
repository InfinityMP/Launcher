#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "core/identity/Friends.h"

using namespace infinity::core::identity;

namespace {

class FakeApi final : public IIdentityApi {
  public:
    std::mutex m;
    int sign_ins = 0;
    bool expire_next = false;        // the next Friends answers 401 once
    ApiStatus refuse_sign_in;        // StartPresence answers it when set
    std::vector<std::pair<FriendAction, std::string>> acts;
    std::string refuse_code;         // ActOnFriend refuses with it

    const std::string &Origin() const override { return origin_; }
    ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &) override { return {}; }
    ApiResult<SignInProgress> PollDiscordSignIn(const std::string &) override { return {}; }
    ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &, const std::string &) override { return {}; }
    ApiResult<Presence> StartPresence(const std::string &name, const std::string &) override {
        const std::lock_guard lock(m);
        ++sign_ins;
        ApiResult<Presence> r;
        if (refuse_sign_in.status) return r.status = refuse_sign_in, r;
        r.status.status = 200;
        r.value.token = "token-" + std::to_string(sign_ins), r.value.name = name;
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
    ApiStatus EndPresence(const std::string &) override {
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