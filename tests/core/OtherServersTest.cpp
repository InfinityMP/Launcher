// Playing on servers that are not Infinity's: the player's account there (the sign-in in the browser, the session, the ticket) and a game's
// start, all as its infinity.json describes them, against a service made here.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/InstallInspector.h"
#include "core/games/OtherServersPlay.h"
#include "core/games/PlayPlaces.h"
#include "core/games/PlaySession.h"
#include "core/online/RoomCommunity.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;
using Phase = GameAccountSnapshot::Phase;

namespace {

const std::string kTicket = "u1|Rafa Q#0007|2000003600|2000000000.00ff";
const std::string kApi = "https://api.town.example";
const WebSignIn kHow{"https://town.example/in?port={port}&state={state}", "https://town.example/account", kApi + "/session", kApi + "/end", kApi + "/ticket", "",
                     "{account}|{name}|{expires}|{issued}.{signature}", "{install}/keep/online.ticket", {}};

// The accounts service: one session, whose refresh token is another after each use.
class Service {
  public:
    WebAnswer Post(const std::string &url, const std::map<std::string, std::string> &with, const std::string &bearer, const std::string &json) {
        const std::lock_guard lock(mutex);
        asked.push_back(url), headers = with;
        if (away) return {};
        if (url == kApi + "/session") {
            if (json != "{\"refresh_token\":\"" + refresh + "\"}") return {400, R"({"error_code":"refresh_token_not_found","msg":"Invalid Refresh Token"})"};
            ++used;
            refresh = "refresh" + std::to_string(used), access = "access" + std::to_string(used);
            return {200, R"({"access_token":")" + access + R"(","refresh_token":")" + refresh + R"(","expires_in":)" + std::to_string(lasts) + "}"};
        }
        if (bearer != access) return {401, R"({"code":"PGRST301"})"};
        if (url == kApi + "/end") return ++left, WebAnswer{204, ""};
        return ticket.empty() ? WebAnswer{400, R"({"code":"P0001"})"} : WebAnswer{200, "\"" + ticket + "\""};
    }
    WebPost Asked() {
        return [this](const auto &url, const auto &with, const auto &bearer, const auto &json) { return Post(url, with, bearer, json); };
    }
    std::mutex mutex;
    std::vector<std::string> asked;
    std::map<std::string, std::string> headers;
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
    std::unique_ptr<WebAccount> Launcher(std::chrono::milliseconds patience = std::chrono::minutes(1)) {
        return std::make_unique<WebAccount>("Town Network", kHow, std::make_shared<Store>(kept), "town", service.Asked(), patience);
    }
    std::string Kept() { return kept->Get("town").value_or(""); }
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

void SignedIn(World &world, WebAccount &account) {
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

TEST_CASE("another server's account: what the browser came back with") {
    const auto token = [](const std::string &line) { return WebReturnFrom(line, "ab12").refresh_token; };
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
    CHECK(WebReturnFrom("GET /callback?state=&refresh_token=r1 HTTP/1.1", "").refresh_token.empty());
    const WebReturn no = WebReturnFrom("GET /callback?state=ab12&error=access_denied&error_description=The+user+said%20no%0a HTTP/1.1", "ab12");
    CHECK(no.error == "The user said no");
    CHECK(no.refresh_token.empty());
    CHECK(WebReturnFrom("GET /callback?state=zz&error=access_denied HTTP/1.1", "ab12").error.empty());
}

TEST_CASE("another server's account: only the service itself ends a session") {
    CHECK(SessionEnded({400, R"({"error":"invalid_grant"})"}));
    CHECK(SessionEnded({400, R"({"code":400,"error_code":"refresh_token_already_used","msg":"x"})"}));
    CHECK(SessionEnded({401, R"({"error_code":"user_banned"})"}));
    CHECK_FALSE(SessionEnded({400, R"({"error_code":"validation_failed","msg":"no"})"}));
    CHECK_FALSE(SessionEnded({401, "<html>sign in to this network</html>"}));
    CHECK_FALSE(SessionEnded({500, R"({"error":"invalid_grant"})"}));
    CHECK_FALSE(SessionEnded({0, ""}));
}

TEST_CASE("another server's account: signing in through the browser, and out") {
    World world;
    auto account = world.Launcher();
    CHECK(account->Snapshot().phase == Phase::SignedOut);
    CHECK(account->NewTicket().signed_out);
    const std::string page = account->SignIn(kPages);
    CHECK(page.starts_with("https://town.example/in?port="));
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

TEST_CASE("another server's account: a sign-in that does not go through says why, and can be tried again") {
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

TEST_CASE("another server's account: the session is renewed when it must be, and lost only when the service says so") {
    World world;
    auto account = world.Launcher();
    SignedIn(world, *account);
    world.service.access = "another"; // the access token ended early
    CHECK(account->NewTicket().text == kTicket);
    CHECK(world.service.used == 2);
    world.service.away = true;
    WebAccount::Ticket none = account->NewTicket();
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

TEST_CASE("another server's account: a session that could not be kept is not taken for the older one in the store") {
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

TEST_CASE("another server's account: what a ticket says of itself, and when the next one is due") {
    using std::chrono::seconds;
    const auto due = [](const std::string &ticket) {
        const auto parts = TicketParts(kHow.ticket_format, ticket);
        return parts ? TicketRenewal(*parts) : std::chrono::milliseconds(-1);
    };
    CHECK(TicketParts(kHow.ticket_format, kTicket)->at("name") == "Rafa Q#0007");
    CHECK(due("u|n|2000001200|2000000000.ff") == seconds(600));
    CHECK(due("u|n|2000036000|2000000000.ff") == seconds(1800)); // a computer that slept would find it over
    CHECK(due("u|n|2000000060|2000000000.ff") == seconds(120));
    CHECK(due("u|n|2000001200|2000000000|more|of it.ff") == seconds(600));
    CHECK(due("u|n|4000000000.ff") == seconds(1800)); // it does not say when it was made
    CHECK(TicketParts(kHow.ticket_format, "u|Rafa Q#0007|4000000000.ff")->at("name") == "Rafa Q#0007");
    CHECK(due("u|n|1.ff") == seconds(120)); // over already, as this computer's clock has it
    for (const char *not_one : {"u|n|nonsense.ff", "u||2000001200.ff", "u", "", " u|n|1.ff", "u|n\n|1.ff", "u|n\xc3\xa9|1.ff"}) CHECK_FALSE(TicketParts(kHow.ticket_format, not_one));
    CHECK(TicketRenewal(*TicketParts("", "anything")) == std::chrono::minutes(5)); // it does not say
    CHECK_FALSE(TicketParts("v1.{name}", "v2.Rafa"));
}

TEST_CASE("tickets: renewed while the game runs, sooner after a failure") {
    TicketKeeper keeper(std::chrono::milliseconds(1));
    const fs::path file = fs::temp_directory_path() / "infinity-tests" / "ticket-renew" / "t.txt";
    fs::remove_all(file.parent_path());
    int asked = 0, checks = 0;
    keeper.Keep([&]() -> std::optional<TicketKeeper::Ticket> { return ++asked == 1 ? std::nullopt : std::optional(TicketKeeper::Ticket{"t" + std::to_string(asked), std::chrono::milliseconds(5)}); },
                std::chrono::milliseconds(5), file, [&] { return ++checks <= 3; });
    CHECK(asked == 3);
    CHECK(checks == 4);
    CHECK(Text(file) == "t3");
    CHECK_FALSE(fs::exists(fs::path(file) += ".tmp"));
}

TEST_CASE("tickets: the launcher closing keeps the game's until the game ends, then lets go at once") {
    TicketKeeper keeper(std::chrono::seconds(30), std::chrono::milliseconds(1));
    std::atomic<int> asked{0}, checks{0};
    keeper.Start([&]() -> std::optional<TicketKeeper::Ticket> { return ++asked, std::nullopt; }, std::chrono::hours(1), "never-written", [&] { return ++checks <= 3; });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(checks == 0); // a renewal an hour away: nothing to look at yet
    const auto closed = std::chrono::steady_clock::now();
    keeper.Close();
    CHECK(checks == 4); // looked at every millisecond once closing, until the game ended
    CHECK(asked == 0);  // no ticket was due
    CHECK(std::chrono::steady_clock::now() - closed < std::chrono::seconds(5));
}

namespace {

// A game that runs until it is told to end, and what it was started with.
class Games final : public system::IProcessLauncher {
  public:
    struct Running final : system::IProcess {
        explicit Running(std::shared_ptr<std::atomic<bool>> on) : on_(std::move(on)) {}
        int64_t Pid() const override { return 1; }
        std::optional<int> ExitCode() override { return *on_ ? std::nullopt : std::optional(0); }
        std::optional<int> Wait(int) override {
            while (*on_) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return 0;
        }
        void Stop(bool) override { *on_ = false; }
        std::unique_ptr<system::IProcess> Restarted() override { return again_ ? std::make_unique<Running>(std::exchange(again_, nullptr)) : nullptr; }
        std::shared_ptr<std::atomic<bool>> on_, again_;
    };
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler, std::string *) override {
        env = spec.env;
        on = std::make_shared<std::atomic<bool>>(true);
        auto process = std::make_unique<Running>(on);
        process->again_ = std::exchange(again, nullptr);
        return process;
    }
    std::map<std::string, std::string> env;
    std::shared_ptr<std::atomic<bool>> on, again; // again: of the one it starts itself as
};
// Infinity's own start of the game.
class ForInfinity final : public ILaunchAdapter {
  public:
    bool Applies(const InstallFacts &, const LaunchContext &, std::string *) const override { return true; }
    std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &, std::string *error) override {
        ++starts;
        AdapterStart start;
        start.spec = *BuildStartCommand(facts, context, error);
        start.spec.env["SERVER"] = "infinity's";
        return start;
    }
    void BeforeStart(const InstallFacts &) override { ++before; }
    int starts = 0, before = 0;
};

} // namespace

TEST_CASE("another server: the game starts there as its infinity.json says, and nothing of Infinity's is used") {
    const std::vector<GameFiles> files = {{R"({"format":1,"name":"G","repo":"a/g","start":{"program":["g.exe"],"env":{"SERVER":"none"}},
        "config":[{"id":"net","format":"word","file":[{"path":"{install}/net.txt"}]}],
        "settings":[{"id":"network","in":"net","label":"Play on","defaults":{"net":"infinity"},
            "choices":[{"label":"I","set":{"net":"infinity"}},{"label":"T","set":{"net":"town"}},{"label":"F","set":{"net":"field"}},{"label":"Off","set":{"net":"offline"}}]}]})",
                                           R"({"id":"g","name":"G","repo":"a/g","accepted_repos":["a/g"],"launch_adapter":"its-own","proof":["g.exe"],
        "other_servers":{"setting":"network","infinity":"infinity","list":[
            {"value":"town","name":"Town Network","env":{"SERVER":"town","TICKET":"{ticket_file}"},"sign_in":{"page":"https://town.example/in?port={port}&state={state}",
                "refresh":"https://api.town.example/session","sign_out":"https://api.town.example/end","ticket":"https://api.town.example/ticket",
                "ticket_format":"{account}|{name}|{expires}|{issued}.{signature}","ticket_file":"{install}/keep/online.ticket","headers":{"apikey":"public"}}},
            {"value":"field","name":"Field","env":{"SERVER":"field"}},
            {"value":"offline","offline":true}]}})"}};
    const BuiltInCatalog catalog(files);
    REQUIRE_MESSAGE(catalog.Errors().empty(), catalog.Errors().front());
    const fs::path install = fs::temp_directory_path() / "infinity-tests" / "other-server-play", ticket = install / "keep" / "online.ticket";
    fs::remove_all(install);
    Touch(install / "g.exe"), Touch(install / "recomplauncher.json", std::string(files.front().recomplauncher_json));
    const InstallFacts facts = InspectInstall(catalog, install);
    REQUIRE(facts.game);

    World world;
    OtherServersPlay servers(world.kept, world.service.Asked());
    LaunchAdapters adapters;
    auto owned = std::make_unique<ForInfinity>();
    ForInfinity &ours = *owned;
    adapters.Add("its-own", std::move(owned));
    Games games;
    PlaySession play(games);
    play.UseAdapters(adapters), play.UseOtherServers(servers);
    const auto go = [&](const std::string &where) {
        std::string error;
        REQUIRE_MESSAGE(PlayAt(facts, where, &error), error);
        REQUIRE(play.Play(facts, {}, nullptr, {}));
        REQUIRE(Until([&] { return play.Snapshot().phase == PlaySnapshot::Phase::Running; }));
        const PlaySnapshot now = play.Snapshot();
        *games.on = false;
        REQUIRE(Until([&] { return play.Snapshot().phase == PlaySnapshot::Phase::Ended; }));
        return now.offline;
    };

    CHECK_FALSE(go(""));
    CHECK(games.env.at("SERVER") == "infinity's");
    CHECK(ours.starts == 1);

    CHECK_FALSE(go("field")); // a server without a sign-in of the launcher's
    CHECK(games.env.at("SERVER") == "field");
    CHECK_FALSE(go("offline"));
    CHECK(games.env.at("SERVER") == "none");
    CHECK(world.service.asked.empty());

    Touch(ticket, "somebody's");
    auto offline = go("town");
    REQUIRE(offline);
    CHECK((offline->service == "Town Network" && offline->why == OfflineStart::Why::SignedOut));
    CHECK(games.env.at("SERVER") == "none"); // as its own start says
    CHECK_FALSE(games.env.contains("TICKET"));
    CHECK_FALSE(fs::exists(ticket));

    WebAccount *account = servers.AccountOf(facts.game->infinity, PlacesOf(facts).front().server);
    REQUIRE(account);
    CHECK(account->Service() == "Town Network");
    SignedIn(world, *account);
    CHECK_FALSE(go("town"));
    CHECK(games.env.at("SERVER") == "town");
    CHECK(games.env.at("TICKET") == platform::ToUtf8(ticket));
    CHECK(Text(ticket) == kTicket);
    CHECK(world.service.headers == std::map<std::string, std::string>{{"apikey", "public"}});

    // a game that starts itself again is the same one, until the new one ends
    const auto again = games.again = std::make_shared<std::atomic<bool>>(true);
    REQUIRE(play.Play(facts, {}, nullptr, {}));
    REQUIRE(Until([&] { return play.Snapshot().phase == PlaySnapshot::Phase::Running; }));
    *games.on = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(play.Snapshot().phase == PlaySnapshot::Phase::Running);
    play.Stop();
    CHECK_FALSE(*again);
    CHECK(Until([&] { return play.Snapshot().phase == PlaySnapshot::Phase::Ended; }));

    world.service.away = true;
    offline = go("town");
    REQUIRE(offline);
    CHECK(offline->why == OfflineStart::Why::NoAnswer);
    world.service.away = false;
    CHECK(ours.starts == 1);  // never again after the first
    CHECK(ours.before == 7); // what the recomp itself needs is done wherever it plays

    // another app that copies all of it gets nothing of the session, nor does one address of its own
    InfinityProfile other = facts.game->infinity;
    other.app = "copycat";
    WebAccount *theirs = servers.AccountOf(other, PlacesOf(facts).front().server);
    CHECK(theirs != account);
    CHECK(theirs->NewTicket().signed_out);
    CHECK(account->NewTicket().text == kTicket);
    OtherServers::Server copy = PlacesOf(facts).front().server;
    copy.sign_in->ticket = "https://elsewhere.example/ticket";
    CHECK(servers.AccountOf(facts.game->infinity, copy) != account);
    CHECK(servers.AccountOf(facts.game->infinity, copy)->NewTicket().signed_out);
    CHECK(servers.AccountOf(facts.game->infinity, PlacesOf(facts).back().server) == nullptr);
}