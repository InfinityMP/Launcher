#include <doctest/doctest.h>
#include <algorithm>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include <yyjson.h>

#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/InstallInspector.h"
#include "core/games/JsonRead.h"
#include "core/games/adapters/Mk8Online.h"
#include "core/online/Seats.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;
using namespace infinity::core;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

const char *kCandidate = R"({"schema":2,"profile":"mk8d-smm2-experimental","gameplay_verified":false,"infinity_supported":true,"executable":{"path":"C:/mk8/game.exe"}})";
const char *kMii = R"({"schema":1,"id":[1,2,3,4,5,6,64,8,128,10,11,12,13,14,15,16],"appearance":{"name":"Rafa","color":0,"gender":0}})";

class FakeTokens final : public identity::IIdentityTokens {
  public:
    identity::ApiResult<std::string> IdentityToken(const std::string &aud) override {
        asked = aud;
        identity::ApiResult<std::string> r;
        r.status.status = signed_in ? 200 : 0;
        r.status.code = signed_in ? "" : "NOT_SIGNED_IN";
        r.value = "token";
        return r;
    }
    bool signed_in = true;
    std::string asked;
};

// A server with a line: the join is in line at place 2, each poll moves up one, then the seat.
class FakeSeats final : public online::ISeatApi {
  public:
    identity::ApiResult<online::SeatLobby> Status(const std::string &) override {
        identity::ApiResult<online::SeatLobby> r;
        r.status.status = 200;
        r.value = {"203.0.113.5:44300", "PEM"};
        return r;
    }
    identity::ApiResult<online::SeatView> Join(const std::string &, const std::string &token) override {
        identity::ApiResult<online::SeatView> r;
        r.status.status = 201;
        joined_with = token;
        r.value.id = "abc123";
        r.value.key = "secret-key";
        r.value.position = place;
        r.value.next_poll_ms = 1;
        return r;
    }
    identity::ApiResult<online::SeatView> Poll(const std::string &, const std::string &id, const std::string &key) override {
        identity::ApiResult<online::SeatView> r;
        r.status.status = 200;
        polled_with = id + "/" + key;
        place = std::max(place - 1, 0);
        r.value.position = place;
        r.value.next_poll_ms = 1;
        if (!place) r.value.ticket = "a.b-c_d";
        return r;
    }
    void Leave(const std::string &, const std::string &id, const std::string &) override { left.push_back(id); }

    int place = 2;
    std::string joined_with, polled_with;
    std::vector<std::string> left;
};

} // namespace

TEST_CASE("seats: a place in line, kept until the server gives the seat") {
    FakeSeats api;
    FakeTokens tokens;
    online::SeatTaker taker(api, tokens);
    std::vector<int> places;
    std::atomic<bool> cancelled{false};
    std::string error;
    const auto seat = taker.Take("https://play.example.net", [&](int p) { places.push_back(p); }, cancelled, &error);
    REQUIRE(seat);
    CHECK(tokens.asked == "https://play.example.net"); // the identity token is for that server alone
    CHECK(api.joined_with == "token");
    CHECK(api.polled_with == "abc123/secret-key");
    CHECK(seat->view.ticket == "a.b-c_d");
    CHECK(seat->view.key == "secret-key"); // kept: a poll's view has none
    CHECK(seat->lobby.certificate == "PEM");
    CHECK(places == std::vector<int>{2, 1});
    CHECK(api.left.empty());
}

TEST_CASE("seats: no sign-in, no seat; stopping the wait gives the place back") {
    FakeSeats api;
    FakeTokens tokens;
    online::SeatTaker taker(api, tokens);
    std::atomic<bool> cancelled{false};
    std::string error;
    tokens.signed_in = false;
    CHECK_FALSE(taker.Take("https://play.example.net", {}, cancelled, &error));
    CHECK(error == "NOT_SIGNED_IN");
    tokens.signed_in = true;
    cancelled = true;
    CHECK_FALSE(taker.Take("https://play.example.net", {}, cancelled, &error));
    CHECK(error == "CANCELLED");
    CHECK(api.left == std::vector<std::string>{"abc123"});
}

TEST_CASE("mk8: what its data folder says of a start online") {
    const fs::path local = Fresh("mk8-data");
    CHECK(ReadMk8Data(local).refusal == "no-build");
    Touch(local / "candidate.json", kCandidate);
    CHECK(ReadMk8Data(local).refusal == "no-mii"); // its --play opens the Mii editor first
    Touch(local / "mii-profile.json", kMii);
    Mk8Data data = ReadMk8Data(local);
    CHECK(data.refusal.empty());
    CHECK(data.candidate);
    CHECK(data.mii_name == "Rafa");
    Touch(local / "ctgp.json", R"({"enabled":true})");
    CHECK(ReadMk8Data(local).refusal == "ctgp");
    Touch(local / "ctgp.json", R"({"enabled":false})");
    Touch(local / "profiles" / "0102030405064008800a0b0c0d0e0f10" / "native-head.json", R"({"enabled":true})");
    CHECK(ReadMk8Data(local).refusal == "mii-head");
    fs::remove_all(local / "profiles");
    // a verified build plays before the candidate
    Touch(local / "active.json", R"({"schema":2,"profile":"mk8d-smm2-qualified","gameplay_verified":true,"infinity_supported":false})");
    data = ReadMk8Data(local);
    CHECK_FALSE(data.candidate);
    CHECK(data.refusal == "build-without-infinity");
}

TEST_CASE("start: every online mod has what the launcher fills in for it") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const GameDescriptor &g : catalog.All()) {
        if (!g.infinity.mod) continue;
        CAPTURE(g.Id());
        REQUIRE(g.infinity.mod->online);
        CHECK_FALSE(g.infinity.mod->online->name_key.empty());
        // a mod that signs in needs its server's key and its secret's together; one that only shows a name has neither
        CHECK(g.infinity.mod->online->server_key.empty() == g.infinity.mod->online->secret_key.empty());
    }
    REQUIRE(catalog.Find("mkw"));
    CHECK(catalog.Find("mkw")->infinity.player_folder.has_value());
}

TEST_CASE("mk8: a player without a Mii gets one named as they are; one there is never replaced") {
    const fs::path local = Fresh("mk8-first-mii");
    Touch(local / "candidate.json", kCandidate);
    Mk8Data data = ReadMk8Data(local, "InfinityPlayer");
    CHECK(data.refusal.empty());
    CHECK(data.new_mii);
    CHECK(data.mii_name == "InfinityPl");
    REQUIRE(WriteMk8Mii(local, data.mii_name));
    data = ReadMk8Data(local, "Another");
    CHECK_FALSE(data.new_mii);
    CHECK(data.mii_name == "InfinityPl");
    CHECK_FALSE(WriteMk8Mii(local, "Another"));
    std::ifstream in(local / "mii-profile.json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    yyjson_doc *doc = yyjson_read(text.data(), text.size(), 0);
    REQUIRE(doc);
    yyjson_val *id = json::Get(yyjson_doc_get_root(doc), "id");
    REQUIRE(yyjson_arr_size(id) == 16);
    CHECK((yyjson_get_int(yyjson_arr_get(id, 8)) & 0xC0) == 0x80); // what mii.rs checks
    yyjson_doc_free(doc);
    in.close();
    Touch(local / "mii-profile.json", "broken"); // MK8-online keeps a damaged one aside itself
    CHECK(ReadMk8Data(local, "Rafa").refusal == "no-mii");
}

TEST_CASE("mk8: the game server the runtime is sent to, and the ticket it takes") {
    auto none = [](const std::string &) { return std::optional<std::string>(); };
    auto dns = [](const std::string &) { return std::optional<std::string>("198.51.100.7"); };
    CHECK(Mk8GameServer("203.0.113.5:44300", false, none) == std::optional<std::string>("203.0.113.5:44300"));
    CHECK(Mk8GameServer("play.example.net:44300", false, dns) == std::optional<std::string>("198.51.100.7:44300"));
    // never into the player's own network from a server on the internet
    for (const char *lobby : {"127.0.0.1:44300", "10.0.0.2:44300", "192.168.1.20:44300", "172.16.0.1:44300", "169.254.1.1:44300",
                              "100.64.0.1:44300", "0.0.0.0:44300"})
        CHECK_FALSE(Mk8GameServer(lobby, false, none));
    CHECK(Mk8GameServer("127.0.0.1:44300", true, none) == std::optional<std::string>("127.0.0.1:44300"));
    CHECK_FALSE(Mk8GameServer("127.0.0.1:65533", true, none));
    CHECK_FALSE(Mk8GameServer("127.0.0.1", true, none));
    CHECK(Mk8TicketUsable("a.b-c_d"));
    CHECK_FALSE(Mk8TicketUsable("a\"b"));
    CHECK_FALSE(Mk8TicketUsable(std::string(400, 'a')));
}

TEST_CASE("mk8: the supervisor's request carries the build, the Mii and the seat") {
    const fs::path local = Fresh("mk8-request");
    Touch(local / "candidate.json", kCandidate);
    Touch(local / "mii-profile.json", kMii);
    const Mk8Data data = ReadMk8Data(local);
    online::HeldSeat seat{"https://play.example.net", {"play.example.net:44300", "PEM"}, {"abc123", "secret-key", "tic.ket", 0, 5000}};
    const std::string text = Mk8SupervisorRequest(local / "root", local, data, "pt-BR", seat, "Rafa-Online", "198.51.100.7:44300", "play.example.net");
    CHECK(text.find('\n') == std::string::npos); // one line
    yyjson_doc *doc = yyjson_read(text.data(), text.size(), 0);
    REQUIRE(doc);
    yyjson_val *r = yyjson_doc_get_root(doc);
    using json::Get;
    using json::Str;
    CHECK(Str(r, "username") == "Rafa");
    CHECK(Str(r, "browser_language") == "pt-BR");
    CHECK(yyjson_get_bool(Get(r, "candidate")));
    CHECK(yyjson_is_null(Get(r, "network")));
    CHECK(Str(Get(r, "install"), "profile") == "mk8d-smm2-experimental");
    yyjson_val *s = Get(r, "infinity");
    CHECK(Str(s, "server") == "https://play.example.net");
    CHECK(Str(s, "player") == "Rafa-Online"); // the account, not the Mii: 0.10 does not start without it
    CHECK(Str(s, "key") == "secret-key");
    CHECK(Str(s, "ticket") == "tic.ket");
    CHECK(Str(s, "address") == "198.51.100.7:44300");
    CHECK(Str(s, "name") == "play.example.net");
    CHECK(Str(s, "certificates") == "PEM");
    CHECK(yyjson_get_uint(Get(s, "wait_ms")) == 5000);
    yyjson_doc_free(doc);
}

TEST_CASE("mk8: its unpacked sources beside a portable copy") {
    const fs::path dir = Fresh("mk8-root");
    Touch(dir / "Launcher.exe");
    Touch(dir / "portable.txt");
    CHECK(FindMk8Root(dir / "Launcher.exe").empty());
    Touch(dir / "portable" / "0123456789abcdef" / "toolchain" / "settings_layout.py");
    Touch(dir / "portable" / "not-a-payload" / "toolchain" / "settings_layout.py");
    CHECK(FindMk8Root(dir / "Launcher.exe") == dir / "portable" / "0123456789abcdef");
    // another version's, newer: the program's own still wins (its payload id is in it)
    Touch(dir / "portable" / "fedcba9876543210" / "toolchain" / "settings_layout.py");
    Touch(dir / "Launcher.exe", "MZ...0123456789abcdef_payload...");
    CHECK(FindMk8Root(dir / "Launcher.exe") == dir / "portable" / "0123456789abcdef");
}

TEST_CASE("start: Play goes straight into the game; the caret's start is the recomp's own front end") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("start-front-end");
    Touch(dir / "Launcher.exe");
    Touch(dir / "portable.txt");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    REQUIRE(facts.game->Id() == "mk8");
    CHECK(facts.game->infinity.launch_adapter == "mk8-online");
    CHECK(facts.HasFrontEnd()); // Play goes past it, with --play
    LaunchContext context;
    const auto direct = BuildStartCommand(facts, context, nullptr);
    REQUIRE(direct);
    REQUIRE_FALSE(direct->args.empty());
    CHECK(direct->args.front() == "--play");
    context.front_end = true;
    const auto own = BuildStartCommand(facts, context, nullptr);
    REQUIRE(own);
    CHECK(std::find(own->args.begin(), own->args.end(), "--play") == own->args.end());
    CHECK(std::find(own->args.begin(), own->args.end(), "--data-dir") != own->args.end());
}

TEST_CASE("start: a game with an adapter and no launcher of its own has none to open") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("start-adapter-alone");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"InfinityMP/OpenSmash-Ultimate","start":{"program":["game.exe"]}})");
    Touch(dir / "game.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    REQUIRE(facts.game->Id() == "ssbu");
    REQUIRE_FALSE(facts.game->infinity.launch_adapter.empty());
    CHECK_FALSE(facts.HasFrontEnd());
}

TEST_CASE("start: MKW's own launcher opens from the caret: no mod argument, which would skip it, and always shown") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("start-env-front-end");
    // an install whose own manifest still skips the start screen: the caret's start unsets it all the same
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"],"env":{"MKW_START_SCREEN":"skip"}}})");
    Touch(dir / "mkw.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    REQUIRE(facts.game->Id() == "mkw");
    LaunchContext context;
    const auto direct = BuildStartCommand(facts, context, nullptr);
    REQUIRE(direct);
    CHECK(direct->env.at("MKW_START_SCREEN") == "skip");
    CHECK(direct->args == std::vector<std::string>{"--mod", "mkwmp"});
    context.front_end = true;
    const auto own = BuildStartCommand(facts, context, nullptr);
    REQUIRE(own);
    CHECK(own->env.at("MKW_START_SCREEN") == "always"); // on a Steam Deck too, where the recomp's own choice is to skip it
    CHECK(std::find(own->unset_env.begin(), own->unset_env.end(), "MKW_START_SCREEN") == own->unset_env.end());
    CHECK(own->args.empty());
}

TEST_CASE("start: the caret opens the recomp's own launcher, another program of the install, with nothing of Play's") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("start-front-end-program");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"InfinityMP/mtf-recompiled","start":{"program":["mtf-recomp.exe"],"env":{"MTF_UPDATE_CHECK":"0"}}})");
    Touch(dir / "mtf-recomp.exe");
    InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    REQUIRE(facts.game->Id() == "mtf");
    CHECK_FALSE(facts.HasFrontEnd()); // its setup is gone: nothing else to open
    Touch(dir / "MTF-Recomp-Setup.exe");
    CHECK(facts.HasFrontEnd());
    LaunchContext context;
    context.with_mod = true;
    const auto play = BuildStartCommand(facts, context, nullptr);
    REQUIRE(play);
    CHECK(fs::path(play->program).filename() == "mtf-recomp.exe");
    context.front_end = true;
    const auto own = BuildStartCommand(facts, context, nullptr);
    REQUIRE(own);
    CHECK(fs::path(own->program).filename() == "MTF-Recomp-Setup.exe");
    CHECK(own->args.empty()); // no --mod: the recomp's launcher starts the game its own way
}

TEST_CASE("start: GoldenEye's setup window, shown from the caret and skipped by Play") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("start-front-end-args");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"InfinityMP/GoldenEye-007-XBLA-PC-Recomp","start":{"program":["resources/runtime/GoldenEye 007.exe"]}})");
    Touch(dir / "resources" / "runtime" / "GoldenEye 007.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    REQUIRE(facts.game->Id() == "goldeneye");
    CHECK(facts.HasFrontEnd());
    LaunchContext context;
    const auto play = BuildStartCommand(facts, context, nullptr);
    REQUIRE(play);
    CHECK(play->args.front() == "--ge_show_setup=false");
    context.front_end = true;
    const auto own = BuildStartCommand(facts, context, nullptr);
    REQUIRE(own);
    CHECK(own->args.front() == "--ge_show_setup=true");
}