// The player's OpenSmash account (sign-in in the browser, the session, the ticket) and Super Smash Bros. Ultimate's start on each
// network, against an accounts service made here: nothing of it asks OpenSmash's.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/InstallInspector.h"
#include "core/games/adapters/OpenSmash.h"
#include "core/games/adapters/OpenSmashAccount.h"
#include "core/online/RoomCommunity.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;
using Phase = GameAccountSnapshot::Phase;

namespace {

const std::string kTicket = "u1|Rafa Q#0007|2000003600|2000000000.00ff";

// The accounts service: one session, whose refresh token is another after each use.
class Service {
  public:
    SmashAnswer Post(const std::string &path, const std::string &bearer, const std::string &json) {
        const std::lock_guard lock(mutex);
        asked.push_back(path);
        if (away) return {};
        if (path == "/auth/v1/token?grant_type=refresh_token") {
            if (json != "{\"refresh_token\":\"" + refresh + "\"}") return {400, R"({"error_code":"refresh_token_not_found","msg":"Invalid Refresh Token"})"};
            ++used;
            refresh = "refresh" + std::to_string(used), access = "access" + std::to_string(used);
            return {200, R"({"access_token":")" + access + R"(","refresh_token":")" + refresh + R"(","expires_in":)" + std::to_string(lasts) + "}"};
        }
        if (bearer != access) return {401, R"({"code":"PGRST301"})"};
        if (path == "/auth/v1/logout?scope=local") return ++left, SmashAnswer{204, ""};
        return ticket.empty() ? SmashAnswer{400, R"({"code":"P0001"})"} : SmashAnswer{200, "\"" + ticket + "\""};
    }
    SmashAccountPost Asked() {
        return [this](const std::string &path, const std::string &bearer, const std::string &json) { return Post(path, bearer, json); };
    }
    std::mutex mutex;
    std::vector<std::string> asked;
    std::string refresh = "refresh0", access, ticket = kTicket;
    int used = 0, left = 0, lasts = 3600;
    bool away = false;
};

// What the store holds outlives the account, as on the disk.
class Store final : public shares::ISecretStore {
  public:
    explicit Store(std::shared_ptr<shares::SessionSecrets> kept) : kept_(std::move(kept)) {}
    bool Lasting() const override { return true; }
    std::optional<std::string> Get(const std::string &key) override { return kept_->Get(key); }
    bool Put(const std::string &key, const std::string &secret) override { return !full && kept_->Put(key, secret); }
    void Erase(const std::string &key) override { kept_->Erase(key); }
    static inline bool full = false; // nothing more can be kept

  private:
    std::shared_ptr<shares::SessionSecrets> kept_;
};

struct World {
    Service service;
    std::shared_ptr<shares::SessionSecrets> kept = std::make_shared<shares::SessionSecrets>();
    std::unique_ptr<OpenSmashAccount> Launcher(std::chrono::milliseconds patience = std::chrono::minutes(1)) {
        return std::make_unique<OpenSmashAccount>(std::make_unique<Store>(kept), service.Asked(), patience);
    }
    std::string Kept() { return kept->Get("opensmash").value_or(""); }
};

const SignInPages kPages{"welcome", "it failed:", "nothing here"};

std::string Value(const std::string &url, const std::string &name) {
    const size_t at = url.find(name + "=") + name.size() + 1;
    return url.substr(at, url.find('&', at) - at);
}
// The browser comes back from the sign-in page.
online::RoomCommunity::Answer Browser(const std::string &page, const std::string &query, const std::string &state = {}) {
    return online::HttpAnswer("http://127.0.0.1:" + Value(page, "port") + "/callback?state=" + (state.empty() ? Value(page, "state") : state) + "&" + query, 5);
}
template <class Done> bool Until(Done done) {
    for (int i = 0; i < 1000 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return done();
}

void SignedIn(World &world, OpenSmashAccount &account) {
    const std::string page = account.SignIn(kPages);
    REQUIRE(Browser(page, "refresh_token=" + world.service.refresh).status == 200);
    REQUIRE(Until([&] { return !account.Snapshot().name.empty(); }));
}

std::string Text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

} // namespace

TEST_CASE("opensmash account: what the browser came back with") {
    const auto token = [](const std::string &line) { return SmashReturnFrom(line, "ab12").refresh_token; };
    CHECK(token("GET /callback?state=ab12&refresh_token=r-1_x HTTP/1.1") == "r-1_x");
    CHECK(token("GET /callback?refresh_token=a%2Bb&state=ab12 HTTP/1.1") == "a+b");
    CHECK(token("GET /callback?state=other&refresh_token=r1 HTTP/1.1").empty());
    CHECK(token("GET /callback?refresh_token=r1 HTTP/1.1").empty());
    CHECK(token("POST /callback?state=ab12&refresh_token=r1 HTTP/1.1").empty());
    CHECK(token("GET /elsewhere?state=ab12&refresh_token=r1 HTTP/1.1").empty());
    CHECK(token("GET /callback?state=ab12&refresh_token=a%22%7D HTTP/1.1").empty()); // it would end the JSON it goes into
    CHECK(token("GET /callback?state=ab12&refresh_token=a%0d%0ab HTTP/1.1").empty());
    CHECK(token("GET /callback?state=ab12&refresh_token=%4").empty() == false); // an escape cut short is its own letters
    CHECK(token("").empty());
    CHECK(SmashReturnFrom("GET /callback?state=&refresh_token=r1 HTTP/1.1", "").refresh_token.empty());
    const SmashReturn no = SmashReturnFrom("GET /callback?state=ab12&error=access_denied&error_description=The+user+said%20no%0a HTTP/1.1", "ab12");
    CHECK(no.error == "The user said no");
    CHECK(no.refresh_token.empty());
    CHECK(SmashReturnFrom("GET /callback?state=zz&error=access_denied HTTP/1.1", "ab12").error.empty());
}

TEST_CASE("opensmash account: only the service itself ends a session") {
    CHECK(SmashSessionEnded({400, R"({"error":"invalid_grant"})"}));
    CHECK(SmashSessionEnded({400, R"({"code":400,"error_code":"refresh_token_already_used","msg":"x"})"}));
    CHECK(SmashSessionEnded({401, R"({"error_code":"user_banned"})"}));
    CHECK_FALSE(SmashSessionEnded({400, R"({"error_code":"validation_failed","msg":"no"})"}));
    CHECK_FALSE(SmashSessionEnded({401, "<html>sign in to this network</html>"}));
    CHECK_FALSE(SmashSessionEnded({500, R"({"error":"invalid_grant"})"}));
    CHECK_FALSE(SmashSessionEnded({0, ""}));
}

TEST_CASE("opensmash account: signing in through the browser, and out") {
    World world;
    auto account = world.Launcher();
    CHECK(account->Snapshot().phase == Phase::SignedOut);
    CHECK(account->NewTicket().signed_out);
    const std::string page = account->SignIn(kPages);
    CHECK(page.starts_with("https://account.opensmashultimate.com/launcher?port="));
    CHECK(Value(page, "state").size() == 48);
    CHECK(account->Snapshot().phase == Phase::InBrowser);
    CHECK(account->SignIn(kPages) == page); // opened again, the same one
    // another page of the computer that guesses the port gets nowhere
    CHECK(Browser(page, "refresh_token=stolen", "0000").body.find("nothing here") != std::string::npos);
    CHECK(account->Snapshot().phase == Phase::InBrowser);
    CHECK(Browser(page, "refresh_token=refresh0").body.find("welcome") != std::string::npos);
    REQUIRE(Until([&] { return !account->Snapshot().name.empty(); }));
    CHECK(account->Snapshot().phase == Phase::SignedIn);
    CHECK(account->Snapshot().name == "Rafa Q#0007");
    CHECK(world.Kept() == "refresh1\nRafa Q#0007"); // the new token, not the one that came
    CHECK(account->NewTicket().text == kTicket);
    CHECK(world.service.used == 1); // its access token lasts

    account = world.Launcher(); // started again
    CHECK(account->Snapshot().phase == Phase::SignedIn);
    CHECK(account->Snapshot().name == "Rafa Q#0007");
    CHECK(account->NewTicket().text == kTicket);
    CHECK(world.Kept() == "refresh2\nRafa Q#0007");

    account->SignOut();
    CHECK(account->Snapshot().phase == Phase::SignedOut);
    CHECK(world.Kept().empty());
    CHECK(account->NewTicket().signed_out);
    CHECK(Until([&] { const std::lock_guard lock(world.service.mutex); return world.service.left == 1; }));
    CHECK(world.Launcher()->Snapshot().phase == Phase::SignedOut);
}

TEST_CASE("opensmash account: a sign-in that does not go through says why, and can be tried again") {
    World world;
    auto account = world.Launcher(std::chrono::milliseconds(1500));
    const auto failed = [&](const char *error) { return Until([&] { const auto s = account->Snapshot(); return s.phase == Phase::SignedOut && s.error == error; }); };
    std::string page = account->SignIn(kPages);
    CHECK(Browser(page, "error_description=not+%3Cb%3Etoday").body.find("it failed: not &lt;b&gt;today") != std::string::npos);
    CHECK(failed("refused"));
    CHECK(account->Snapshot().detail == "not <b>today");
    page = account->SignIn(kPages);
    Browser(page, "refresh_token=wrong");
    CHECK(failed("ended"));
    world.service.away = true;
    page = account->SignIn(kPages);
    Browser(page, "refresh_token=refresh0");
    CHECK(failed("no-answer"));
    world.service.away = false;
    CHECK_FALSE(account->SignIn(kPages).empty());
    account->CancelSignIn();
    CHECK(account->Snapshot().phase == Phase::SignedOut);
    CHECK(account->Snapshot().error.empty());
    CHECK_FALSE(account->SignIn(kPages).empty());
    CHECK(failed("too-long"));
    CHECK(world.Kept().empty());
    // signed in, but the account cannot play: it stays signed in, and says so
    world.service.ticket.clear();
    page = account->SignIn(kPages);
    Browser(page, "refresh_token=refresh0");
    CHECK(Until([&] { return account->Snapshot().error == "no-ticket"; }));
    CHECK(account->Snapshot().phase == Phase::SignedIn);
    CHECK_FALSE(account->NewTicket().signed_out);
    world.service.ticket = kTicket;
    CHECK(account->NewTicket().text == kTicket);
    CHECK(account->Snapshot().error.empty());
}

TEST_CASE("opensmash account: the session is renewed when it must be, and lost only when the service says so") {
    World world;
    auto account = world.Launcher();
    SignedIn(world, *account);
    world.service.access = "another"; // the access token ended early
    CHECK(account->NewTicket().text == kTicket);
    CHECK(world.service.used == 2);
    world.service.away = true;
    OpenSmashAccount::Ticket none = account->NewTicket();
    CHECK((none.text.empty() && !none.signed_out));
    CHECK(account->Snapshot().phase == Phase::SignedIn);
    world.service.away = false;
    world.service.ticket = "not one";
    CHECK(account->NewTicket().text.empty());
    world.service.ticket = kTicket;

    // another launcher of the player's renewed it since: its token is the one to use
    world.service.lasts = 0;
    auto other = world.Launcher();
    CHECK(other->NewTicket().text == kTicket);
    world.service.access = "another";
    CHECK(account->NewTicket().text == kTicket);
    CHECK(account->Snapshot().phase == Phase::SignedIn);

    world.service.refresh = "ended by the service", world.service.access = "another";
    CHECK(account->NewTicket().signed_out);
    CHECK(account->Snapshot().phase == Phase::SignedOut);
    CHECK(account->Snapshot().error == "ended");
    CHECK(world.Kept().empty());
}

TEST_CASE("opensmash account: a session that could not be kept is not taken for the older one in the store") {
    World world;
    world.service.lasts = 0; // each ticket needs the session renewed
    auto account = world.Launcher();
    SignedIn(world, *account);
    const std::string before = world.Kept();
    Store::full = true;
    for (int i = 0; i < 3; ++i) CHECK(account->NewTicket().text == kTicket);
    CHECK(world.Kept() == before);
    Store::full = false;
    CHECK(account->NewTicket().text == kTicket);
    CHECK(world.Kept().starts_with(world.service.refresh));
    CHECK(account->Snapshot().phase == Phase::SignedIn);
}

TEST_CASE("opensmash: its ticket is renewed at half of its life") {
    using std::chrono::seconds;
    CHECK(OpenSmashRenewal("u|n|2000001200|2000000000.ff") == seconds(600));
    CHECK(OpenSmashRenewal("u|n|2000036000|2000000000.ff") == seconds(1800)); // a computer that slept would find it over
    CHECK(OpenSmashRenewal("u|n|2000000060|2000000000.ff") == seconds(120));
    CHECK(OpenSmashRenewal("u|n|1.ff") == seconds(120)); // over already, as this computer's clock has it
    CHECK(OpenSmashRenewal("u|n|nonsense.ff") == seconds(120));
}

namespace {

class Tokens final : public identity::IIdentityTokens {
  public:
    identity::ApiResult<std::string> IdentityToken(const std::string &) override {
        ++calls;
        identity::ApiResult<std::string> r;
        r.status.status = 200, r.value = "token";
        return r;
    }
    int calls = 0;
};
class Listed final : public IOnlineChoice {
  public:
    OnlineEndpoints For(const InfinityProfile &) override { return {"https://smash.example", "https://id.infinitymp.dev", "", "https://id.infinitymp.dev", 39421}; }
};

} // namespace

TEST_CASE("smash: the game starts on the network its settings name") {
    const std::vector<GameFiles> files = {{R"({"format":1,"name":"S","repo":"a/s","start":{"program":["build/s.exe"],"args":["--online"],"env":{"SSBU_NET_RELAY":"off"}},
        "config":[{"id":"online_network","format":"word","file":[{"path":"{install}/config/online_network.txt"}]}],
        "settings":[{"id":"online_network","in":"online_network","label":"Play online on","defaults":{"online_network":"infinity"},
            "choices":[{"label":"I","set":{"online_network":"infinity"}},{"label":"O","set":{"online_network":"opensmash"}},{"label":"Off","set":{"online_network":"offline"}}]}]})",
                                           R"({"id":"s","name":"S","repo":"a/s","accepted_repos":["a/s"],"launch_adapter":"opensmash","proof":["S.exe"]})"}};
    const BuiltInCatalog catalog(files);
    REQUIRE_MESSAGE(catalog.Errors().empty(), catalog.Errors().front());
    const fs::path install = fs::temp_directory_path() / "infinity-tests" / "smash-networks";
    fs::remove_all(install);
    Touch(install / "S.exe"), Touch(install / "build" / "s.exe");
    Touch(install / "recomplauncher.json", std::string(files.front().recomplauncher_json));
    const InstallFacts facts = InspectInstall(catalog, install);
    REQUIRE(facts.game);

    World world;
    auto owned = world.Launcher();
    OpenSmashAccount &account = *owned;
    Tokens tokens;
    Listed choice;
    std::string player = "Rafa";
    OpenSmashStart start(choice, tokens, [&] { return player; }, std::move(owned),
                         [](const std::string &, const std::string &) { return SmashAnswer{200, R"({"ticket":"a1b2|Rafa|1766300000.00ff"})"}; });
    const std::atomic<bool> cancelled{false};
    const auto go = [&] {
        std::string error;
        auto got = start.Prepare(facts, {}, AdapterProgress{{}, cancelled}, &error);
        REQUIRE_MESSAGE(got, error);
        return *got;
    };
    const auto network = [&](const char *word) { Touch(install / "config" / "online_network.txt", word); };
    REQUIRE(start.Account() == &account);

    // Infinity: without the file, and with a word it does not know
    CHECK(SmashNetworkOf(install) == SmashNetwork::Infinity);
    CHECK(start.OnInfinity(facts));
    CHECK_FALSE(account.InUse(facts));
    AdapterStart got = go();
    CHECK_FALSE(got.offline);
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "smash.example:39421");
    CHECK(got.spec.env.at("SSBU_OFFICIAL_LOBBY") == "smash.example:39421");
    CHECK(got.spec.env.at("SSBU_ONLINE_TICKET_FILE") == platform::ToUtf8(SmashTicketFile(install)));
    network("something\n");
    CHECK(SmashNetworkOf(install) == SmashNetwork::Infinity);
    player.clear();
    got = go();
    REQUIRE(got.offline);
    CHECK((got.offline->service == "Infinity" && got.offline->why == OfflineStart::Why::SignedOut));
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "off"); // as its manifest says
    CHECK_FALSE(got.spec.env.contains("SSBU_ONLINE_TICKET_FILE"));

    // the Servers tab's cards: the same setting
    const auto places = [&] {
        std::string ids;
        for (const PlayPlace &p : start.Places(facts)) ids += p.id + (p.on ? "+ " : "- ");
        return ids;
    };
    CHECK(places() == "opensmash- offline- ");
    CHECK(start.PlayAt(facts, "opensmash"));
    CHECK(SmashNetworkOf(install) == SmashNetwork::OpenSmash);
    CHECK(places() == "opensmash+ offline- ");
    CHECK(account.InUse(facts));
    CHECK(start.PlayAt(facts, "offline"));
    CHECK(places() == "opensmash- offline+ ");
    CHECK(start.PlayAt(facts, ""));
    CHECK(start.OnInfinity(facts));
    CHECK_FALSE(account.InUse(facts));
    CHECK_FALSE(start.PlayAt(facts, "elsewhere"));

    // OpenSmash's servers: no Infinity account needed, and none of it used
    const int asked = tokens.calls;
    network("OpenSmash\r\n");
    CHECK(account.InUse(facts));
    Touch(OpenSmashTicketFile(install), "somebody's");
    got = go();
    REQUIRE(got.offline);
    CHECK((got.offline->service == "OpenSmash" && got.offline->why == OfflineStart::Why::SignedOut));
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "off");
    CHECK_FALSE(fs::exists(OpenSmashTicketFile(install)));
    SignedIn(world, account);
    got = go();
    CHECK_FALSE(got.offline);
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "auto"); // over the manifest's
    CHECK_FALSE(got.spec.env.contains("SSBU_OFFICIAL_LOBBY"));
    CHECK(got.spec.env.at("SSBU_ONLINE_TICKET_FILE") == platform::ToUtf8(OpenSmashTicketFile(install)));
    CHECK(Text(OpenSmashTicketFile(install)) == kTicket);
    world.service.away = true;
    got = go();
    REQUIRE(got.offline);
    CHECK(got.offline->why == OfflineStart::Why::NoAnswer);
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "off");
    world.service.away = false;

    // Offline: nobody is asked, and nothing is to be told
    const size_t posts = world.service.asked.size();
    network("offline\n");
    CHECK_FALSE(start.OnInfinity(facts));
    CHECK_FALSE(account.InUse(facts));
    got = go();
    CHECK_FALSE(got.offline);
    CHECK(got.spec.env.at("SSBU_NET_RELAY") == "off");
    CHECK_FALSE(got.spec.env.contains("SSBU_ONLINE_TICKET_FILE"));
    CHECK(world.service.asked.size() == posts);
    CHECK(tokens.calls == asked);
}
