#include <doctest/doctest.h>

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

#include "core/identity/SignInService.h"

using namespace infinity::core::identity;
using Phase = SignInSnapshot::Phase;

namespace {

class FakeApi final : public IIdentityApi {
  public:
    std::string origin = "https://id.example";
    ApiResult<DiscordSignIn> begin;
    std::deque<ApiResult<SignInProgress>> polls;
    ApiResult<SignInProgress> finish;
    std::string finished_with;
    std::mutex mutex;

    FakeApi() {
        begin.status.status = 200;
        begin.value = {"K7Q2-M9XD", "https://id.example/link?code=K7Q2M9XD", "poll", 600, 1};
    }
    const std::string &Origin() const override { return origin; }
    ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &) override { return begin; }
    ApiResult<SignInProgress> PollDiscordSignIn(const std::string &) override {
        const std::lock_guard lock(mutex);
        if (polls.empty()) return Progress(SignInProgress::State::Waiting);
        auto next = polls.front();
        polls.pop_front();
        return next;
    }
    ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &, const std::string &name) override {
        const std::lock_guard lock(mutex);
        finished_with = name;
        return finish;
    }
    ApiResult<Presence> StartPresence(const std::string &, const std::string &, bool) override { return {}; }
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
    ApiResult<std::vector<std::string>> PlayKeys(const std::string &) override { return {}; }
    ApiResult<std::string> MakePlayKey(const std::string &) override { return {}; }
    ApiStatus EndPresence(const std::string &) override { return {}; }
    ApiResult<PlayerCard> Player(const std::string &, const std::string &) override { return {}; }
    ApiStatus SetFriendsVisibility(const std::string &, const std::string &) override { return {}; }
    ApiResult<FriendList> Friends(const std::string &, const std::string &) override { return {}; }
    ApiResult<std::vector<Invitation>> Invitations(const std::string &) override { return {}; }
    ApiStatus ActOnFriend(const std::string &, FriendAction, const std::string &) override { return {}; }

    static ApiResult<SignInProgress> Progress(SignInProgress::State state) {
        ApiResult<SignInProgress> r;
        r.status.status = 200;
        r.value.state = state;
        return r;
    }
};

class FakeStore final : public IAccountStore {
  public:
    std::map<std::string, Account> accounts;
    bool unreadable = false;
    Read Load(const std::string &origin, Account *out) override {
        if (unreadable) return Read::Unreadable;
        const auto it = accounts.find(origin);
        if (it == accounts.end()) return Read::None;
        *out = it->second;
        return Read::Found;
    }
    bool Save(const std::string &origin, const Account &account) override {
        accounts[origin] = account;
        return true;
    }
    bool Remove(const std::string &origin, const std::string &) override {
        accounts.erase(origin);
        return true;
    }
};

// Waits (a little) for the service's thread to reach a phase.
bool WaitFor(const SignInService &service, Phase phase) {
    for (int i = 0; i < 400; ++i) {
        if (service.Snapshot().phase == phase) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

ApiResult<SignInProgress> Done(const std::string &name) {
    auto r = FakeApi::Progress(SignInProgress::State::Done);
    r.value.name = name;
    r.value.secret = "d.0123abcd.0123456789abcdef0123456789abcdef";
    return r;
}

} // namespace

TEST_CASE("an account kept on this computer is signed in at start") {
    FakeApi api;
    FakeStore store;
    store.accounts[api.origin] = {"anarqz", "d.secret", true, true, ""};
    SignInService service(api, store, "test");
    service.Start();
    CHECK(service.Snapshot().phase == Phase::SignedIn);
    CHECK(service.Snapshot().name == "anarqz");
}

TEST_CASE("no account: signed out, and an unreadable store says so") {
    FakeApi api;
    FakeStore store;
    store.unreadable = true;
    SignInService service(api, store, "test");
    service.Start();
    CHECK(service.Snapshot().phase == Phase::SignedOut);
    CHECK(service.Snapshot().error_code == "STORE_UNREADABLE");
}

TEST_CASE("a Discord sign-in shows the code, then keeps the account") {
    FakeApi api;
    FakeStore store;
    api.polls.push_back(FakeApi::Progress(SignInProgress::State::Confirming));
    api.polls.push_back(Done("anarqz"));
    SignInService service(api, store, "test");
    service.Start();
    service.BeginDiscord();
    REQUIRE(WaitFor(service, Phase::Waiting));
    CHECK(service.Snapshot().code == "K7Q2-M9XD");
    REQUIRE(WaitFor(service, Phase::SignedIn));
    CHECK(service.Snapshot().name == "anarqz");
    REQUIRE(store.accounts.count(api.origin) == 1);
    CHECK(store.accounts[api.origin].name == "anarqz");
    CHECK(store.accounts[api.origin].discord);
}

TEST_CASE("a new Discord account picks its gamertag; a refused one asks again") {
    FakeApi api;
    FakeStore store;
    auto choose = FakeApi::Progress(SignInProgress::State::Choose);
    choose.value.suggested = "player";
    choose.value.discord_name = "Player";
    api.polls.push_back(choose);
    api.finish.status.status = 409;
    api.finish.status.code = "NAME_REGISTERED";
    SignInService service(api, store, "test");
    service.Start();
    service.BeginDiscord();
    REQUIRE(WaitFor(service, Phase::Choosing));
    CHECK(service.Snapshot().suggested == "player");

    service.ChooseGamertag("taken");
    REQUIRE(WaitFor(service, Phase::Choosing));
    for (int i = 0; i < 200 && service.Snapshot().error_code.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(service.Snapshot().error_code == "NAME_REGISTERED");

    api.finish = Done("player2");
    service.ChooseGamertag("player2");
    REQUIRE(WaitFor(service, Phase::SignedIn));
    CHECK(api.finished_with == "player2");
    CHECK(store.accounts[api.origin].name == "player2");
}

TEST_CASE("offline at the start: back to signed out, saying so") {
    FakeApi api;
    FakeStore store;
    api.begin.status.status = 0;
    SignInService service(api, store, "test");
    service.Start();
    service.BeginDiscord();
    for (int i = 0; i < 200 && service.Snapshot().error_code.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(service.Snapshot().phase == Phase::SignedOut);
    CHECK(service.Snapshot().error_code == "OFFLINE");
}

TEST_CASE("refused in the browser: the reason is shown") {
    FakeApi api;
    FakeStore store;
    auto failed = FakeApi::Progress(SignInProgress::State::Failed);
    failed.value.code = "CANCELLED";
    api.polls.push_back(failed);
    SignInService service(api, store, "test");
    service.Start();
    service.BeginDiscord();
    REQUIRE(WaitFor(service, Phase::Waiting));
    for (int i = 0; i < 300 && service.Snapshot().error_code.empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(service.Snapshot().phase == Phase::SignedOut);
    CHECK(service.Snapshot().error_code == "CANCELLED");
}

TEST_CASE("cancel and sign out") {
    FakeApi api;
    FakeStore store;
    SignInService service(api, store, "test");
    service.Start();
    service.BeginDiscord();
    REQUIRE(WaitFor(service, Phase::Waiting));
    service.Cancel();
    CHECK(service.Snapshot().phase == Phase::SignedOut);

    store.accounts[api.origin] = {"anarqz", "d.secret", true, true, ""};
    SignInService again(api, store, "test");
    again.Start();
    REQUIRE(again.Snapshot().phase == Phase::SignedIn);
    again.SignOut();
    CHECK(again.Snapshot().phase == Phase::SignedOut);
    CHECK(again.Snapshot().error_code.empty());
    CHECK(store.accounts.empty());

    store.accounts[api.origin] = {"anarqz", "d.secret", true, true, ""};
    SignInService lost(api, store, "test");
    lost.Start();
    REQUIRE(lost.Snapshot().phase == Phase::SignedIn);
    lost.Lost("ACCOUNT_GONE"); // deleted elsewhere: signed out, saying why
    CHECK(lost.Snapshot().phase == Phase::SignedOut);
    CHECK(lost.Snapshot().error_code == "ACCOUNT_GONE");
    CHECK(store.accounts.empty());
}

TEST_CASE("sign-in: a rename is followed, here and in the store the games read") {
    FakeApi api;
    FakeStore store;
    store.accounts[api.origin] = {"Ana", "d.0123abcd.0123456789abcdef0123456789abcdef", true, true, "v1", ""};
    SignInService service(api, store, "test");
    service.Start();
    REQUIRE(service.Snapshot().phase == Phase::SignedIn);
    service.Renamed("Anna");
    CHECK(service.Snapshot().name == "Anna");
    CHECK(store.accounts[api.origin].name == "Anna");
    CHECK(store.accounts[api.origin].consent);
    // someone else signed in in a game meanwhile: that stands
    store.accounts[api.origin].name = "Bia";
    service.Renamed("Annika");
    CHECK(store.accounts[api.origin].name == "Bia");
}
