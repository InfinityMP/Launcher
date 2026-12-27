#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/InstallInspector.h"
#include "core/games/SetupJob.h"
#include "core/online/Endpoints.h"
#include "core/online/RoomCommunity.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;
using namespace infinity::core::online;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Touch(const fs::path &file, std::string_view text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// Underground 2 as its package leaves it on either system, set up.
fs::path Underground(const char *name, const char *version) {
    const fs::path dir = Fresh(name);
    for (const char *f : {"overbright.exe", "game.exe", "overbright", "game"}) Touch(dir / f);
    Touch(dir / "VERSION", version); // no line end, as the package has it
    Touch(dir / "recompdata" / "game-root.txt", "C:/Games/NFSU2");
    return dir;
}

class NoDownloads final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};

class Ended final : public system::IProcess {
  public:
    int64_t Pid() const override { return 1; }
    std::optional<int> ExitCode() override { return 0; }
    std::optional<int> Wait(int) override { return 0; }
    void Stop(bool) override {}
};

// game --set-root <folder>
class SetRoot final : public system::IProcessLauncher {
  public:
    system::ProcessSpec last;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler on_line, std::string *) override {
        last = spec;
        on_line("progress 1 Ready");
        Touch(fs::path(spec.env.at("NFSU2_DATA_DIR")) / "game-root.txt", spec.args.at(1));
        return std::make_unique<Ended>();
    }
};

} // namespace

TEST_CASE("rooms: the Beholder's list read into lobbies, and nothing in it trusted") {
    const auto rooms = ParseRooms(R"({"game":"overbright","kind":"room","items":[
      {"name":"Full","players":6,"capacity":6,"version":"1","meta":{"code":"0000-0000-000","racing":false}},
      {"name":"  Ann's\u0007 lobby ","players":2,"capacity":6,"version":"0.12.0-infinity.1","meta":{"code":"7K2M-9QXR-4TB","racing":true}},
      {"name":"No code","players":1,"capacity":6,"meta":{}},
      {"name":"Odd code","players":1,"capacity":6,"meta":{"code":"a b; rm -rf"}},
      {"name":"Too many","players":99,"capacity":4,"meta":{"code":"ABC"}}]})");
    REQUIRE(rooms);
    CHECK(rooms->rooms);
    REQUIRE(rooms->lobbies.size() == 3);
    const Lobby &ann = rooms->lobbies.front(); // the one with a seat first
    CHECK(ann.kind_name == "Ann's lobby");
    CHECK(ann.code == "7K2M-9QXR-4TB");
    CHECK(ann.version == "0.12.0-infinity.1");
    CHECK(ann.state == "racing");
    CHECK(ann.taken == 2);
    CHECK(rooms->lobbies[1].taken == 6);
    CHECK(rooms->lobbies[2].taken == 4); // never more than it holds
    CHECK(rooms->in_lobbies == 12);

    CHECK(ParseRooms(R"({"items":[]})")->lobbies.empty());
    CHECK_FALSE(ParseRooms("<html>"));
    CHECK_FALSE(RoomCode("-x"));
    CHECK_FALSE(RoomCode(""));
    CHECK_FALSE(RoomCode(std::string(33, 'A')));
}

TEST_CASE("rooms: those of a game on the Infinity SDK, and its servers") {
    // r0: {1, flags} and the game's own bytes, in base64
    const auto rooms = ParseRooms(R"({"game":"testgame","kind":"room","items":[
      {"id":"a_-9","name":"Ann's","players":1,"capacity":4,"version":"1.2","meta":{"key":"k","r0":"AQAB"}},
      {"id":"bare","name":"Bare","players":2,"capacity":4,"version":"1.2","meta":{"key":"k","r0":"AQA"}},
      {"id":"hid","name":"Hidden","players":1,"capacity":4,"meta":{"key":"k","r0":"AQEB"}},
      {"id":"new","name":"Another form","players":1,"capacity":4,"meta":{"key":"k","r0":"AgAB"}},
      {"id":"no","name":"No description","players":1,"capacity":4,"meta":{"key":"k"}},
      {"id":"a b","name":"Odd id","players":1,"capacity":4,"meta":{"key":"k","r0":"AQAB"}}]})");
    REQUIRE(rooms);
    REQUIRE(rooms->lobbies.size() == 2);
    CHECK(rooms->lobbies[0].code == "bare");
    CHECK(rooms->lobbies[1].code == "a_-9");
    CHECK(rooms->lobbies[1].state.empty());
    CHECK(rooms->lobbies[1].version == "1.2");

    const auto servers = ParseRooms(R"({"kind":"server","items":[
      {"id":"s","name":"EU 1","players":7,"capacity":24,"version":"1.2","endpoint":"https://eu.example.net:7000","meta":{}},
      {"id":"t","name":"Bad","players":7,"capacity":24,"endpoint":"file:///c:/x"}]})");
    REQUIRE(servers);
    REQUIRE(servers->lobbies.size() == 1);
    CHECK(servers->lobbies[0].code == "https://eu.example.net:7000");
}

TEST_CASE("rooms: the month's points and the player's own place") {
    const auto board = ParseMonthBoard(R"({"lines":[{"place":1,"name":"Ann","value":120,"car":"SKYLINE","at":1},{"place":2,"name":"Bo","value":90}]})", "overbright", "2026-12");
    REQUIRE(board);
    CHECK(board->kind == "points");
    CHECK(board->month == "2026-12");
    REQUIRE(board->rows.size() == 2);
    CHECK(board->rows[0].points == 120);
    CHECK(board->rows[1].rank == 2);
    CHECK(ParseMonthBoard(R"({"lines":[]})", "overbright", "2026-12")->rows.empty());
    CHECK_FALSE(ParseMonthBoard(R"({"error":{}})", "overbright", "2026-12"));

    const auto me = ParseMonthPlace(R"({"name":"Cy","month_points":10,"month_place":70})");
    REQUIRE(me);
    CHECK(me->rank == 70);
    CHECK(me->points == 10);
    CHECK_FALSE(ParseMonthPlace(R"({"name":"Cy","month_points":0,"month_place":null})"));
}

TEST_CASE("rooms: only a game with rooms asks for them, and what it asks") {
    std::mutex mutex;
    std::vector<std::string> asked;
    RoomCommunity rooms({[] { return std::string("https://b.example"); }, [] { return std::string("Cy D"); }, [](const std::string &) { return std::string("https://r.example"); }},
                        [&](const std::string &url) {
                            std::lock_guard lock(mutex);
                            asked.push_back(url);
                            if (url.ends_with("/listings")) return RoomCommunity::Answer{200, R"({"items":[{"name":"A","players":1,"capacity":2,"meta":{"code":"AB"}}]})"};
                            if (url.find("/boards/") != std::string::npos) return RoomCommunity::Answer{200, R"({"lines":[{"place":1,"name":"Ann","value":5}]})"};
                            return RoomCommunity::Answer{404, ""}; // no record of the player yet
                        });
    class Network final : public IGameCommunity {
      public:
        int asked = 0;
        CommunitySnapshot Snapshot(const std::string &, const std::string &) override { return ++asked, CommunitySnapshot{}; }
        TracksSnapshot Tracks(const std::string &) override { return {}; }
    } network;
    CommunityByGame all(network);
    all.Use("overbright", rooms);
    all.Snapshot("mkwmp");
    CHECK(network.asked == 1);
    CommunitySnapshot s;
    for (int i = 0; i < 300 && !(s.board && s.lobbies); ++i) {
        s = all.Snapshot("overbright");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(network.asked == 1);
    REQUIRE(s.lobbies);
    CHECK(s.lobbies->lobbies.size() == 1);
    REQUIRE(s.board);
    CHECK(s.board->rows.size() == 1);
    CHECK_FALSE(s.board->me);
    CHECK(s.error.empty());
    std::lock_guard lock(mutex);
    CHECK(asked == std::vector<std::string>{"https://r.example/v1/boards/month?limit=50", "https://r.example/v1/players/Cy%20D",
                                            "https://b.example/v2/overbright/listings"});
}

TEST_CASE("rooms: Join starts the game in the room, and only for that start") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor *game = catalog.Find("overbright");
    REQUIRE(game);
    const InstallFacts facts = InspectInstall(*game, Underground("rooms-join", "0.12.0-infinity.1"));
    REQUIRE(facts.installed);
    REQUIRE(facts.set_up);
    CHECK(facts.version == "0.12.0-infinity.1");

    LaunchContext context;
    const auto play = BuildStartCommand(facts, context, nullptr);
    REQUIRE(play);
    CHECK(fs::path(play->program).stem() == "game");
    CHECK_FALSE(play->env.contains("OVERBRIGHT_INFINITY_JOIN"));
    CHECK(play->env.at("INFINITY_LAUNCHER") == "1");
    context.room = "7K2M-9QXR-4TB";
    CHECK(BuildStartCommand(facts, context, nullptr)->env.at("OVERBRIGHT_INFINITY_JOIN") == "7K2M-9QXR-4TB");
    context.front_end = true; // its own launcher knows nothing of a room
    CHECK_FALSE(BuildStartCommand(facts, context, nullptr)->env.contains("OVERBRIGHT_INFINITY_JOIN"));

    CHECK(RoomProblem(facts, "0.12.0-infinity.1", false).empty());
    CHECK(RoomProblem(facts, "0.12.0-infinity.1", true) == "full");
    CHECK(RoomProblem(facts, "0.12.0-infinity.2", false) == "version");
    InstallFacts bare = facts;
    bare.set_up = false;
    CHECK(RoomProblem(bare, "0.12.0-infinity.1", false) == "setup");
}

TEST_CASE("rooms: a game on the Infinity SDK is told where to go, and of a network of the player's own") {
    std::string error;
    const auto profile = [&](const char *sdk) {
        return ParseInfinityProfile(R"({"id":"t","name":"T","repo":"a/b","server_game":"testgame","sdk":")" + std::string(sdk) + R"(","packages":{}})", &error);
    };
    REQUIRE_MESSAGE(profile("infinity"), error);
    CHECK(profile("infinity")->sdk == Sdk::Infinity);
    CHECK(profile("netplay")->sdk == Sdk::Netplay);
    CHECK_FALSE(profile("")->rooms);

    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    GameDescriptor game = *catalog.Find("overbright");
    game.infinity.sdk = Sdk::Infinity;
    game.infinity.rooms = profile("infinity")->rooms;
    REQUIRE(game.infinity.rooms);
    InstallFacts facts = InspectInstall(game, Underground("rooms-sdk", "1.2"));
    LaunchContext context;
    CHECK_FALSE(BuildStartCommand(facts, context, nullptr)->env.contains("INFINITY_PLAY"));
    context.room = "https://eu.example.net:7000";
    context.env = {{"INFINITY_BEHOLDER", "https://b.example"}};
    const auto play = BuildStartCommand(facts, context, nullptr);
    CHECK(play->env.at("INFINITY_PLAY") == "https://eu.example.net:7000");
    CHECK(play->env.at("INFINITY_BEHOLDER") == "https://b.example");

    // the room's version is that of what plays online
    CHECK(RoomProblem(facts, "1.2", false).empty());
    game.infinity.mod.emplace();
    facts.mod_version = "0.3.0";
    CHECK(RoomProblem(facts, "1.2", false) == "version");
    CHECK(RoomProblem(facts, "0.3.0", false).empty());
}

TEST_CASE("rooms: a network of the player's own is told, Infinity's is not") {
    class Two final : public IEndpoints {
      public:
        std::string identity = "https://id.infinitymp.dev", beholder = "https://beholder.infinitymp.dev";
        std::string Identity() const override { return identity; }
        std::string Beholder() const override { return beholder; }
        bool SetIdentity(std::string_view) override { return false; }
        bool SetBeholder(std::string_view) override { return false; }
    } two;
    CHECK(SdkEnvironment(two).empty());
    two.beholder = "http://127.0.0.1:7462";
    CHECK(SdkEnvironment(two) == std::map<std::string, std::string>{{"INFINITY_BEHOLDER", "http://127.0.0.1:7462"}});
    two.identity = "http://127.0.0.1:7461";
    CHECK(SdkEnvironment(two).size() == 2);
}

// The release's own recomplauncher.json names Infinity's repository, so it stays in the folder: it starts Overbright's
// launcher and has no setup step, which Infinity's manifest gives.
TEST_CASE("setup: a supported build whose own manifest has no setup gets Infinity's") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Underground("rooms-own-manifest", "0.13.0");
    fs::remove(dir / "recompdata" / "game-root.txt");
    Touch(dir / "recomplauncher.json", R"({"format":1,"name":"Overbright","repo":"InfinityMP/overbright",
        "inputs":[{"id":"game","formats":[{"type":"folder"}]}],
        "start":{"program":["overbright.exe","overbright"],"env":{"NFSU2_ROOT":"{input:game}","NFSU2_DATA_DIR":"{data}"}}})");
    const GameDescriptor &game = *catalog.Find("overbright");
    InstallFacts facts = InspectInstall(game, dir);
    REQUIRE(facts.installed);
    CHECK(facts.accepted);
    CHECK_FALSE(facts.set_up);
    const auto setup = BuildPrepareCommand(facts, "C:/Games/NFSU2", {}, 1, false, nullptr);
    REQUIRE(setup);
    CHECK(setup->args.at(0) == "--set-root");
    Touch(dir / "recompdata" / "game-root.txt", "C:/Games/NFSU2");
    facts = InspectInstall(game, dir);
    CHECK(facts.set_up);
    const auto play = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(play);
    CHECK(fs::path(play->program).stem() == "game");
    CHECK_FALSE(play->env.contains("NFSU2_ROOT"));
}

TEST_CASE("setup: a copy from the launcher's cache is kept with a game that reads it each time") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Underground("rooms-keep", "1");
    const fs::path cache = Fresh("rooms-keep-cache") / "12";
    fs::remove(dir / "recompdata" / "game-root.txt");
    Touch(cache / "SPEED2.EXE");
    Touch(cache / "TRACKS" / "L4RA.BUN");
    Touch(dir / "game-files" / "old.bun"); // an earlier setup's
    NoDownloads downloads;
    SetRoot processes;
    SetupJob job(downloads, processes);
    SetupRequest req;
    req.game = catalog.Find("overbright");
    req.install = dir;
    req.copy = cache;
    req.keep_copy = dir / "game-files";
    req.install_mod = false;
    REQUIRE(job.Start(req));
    SetupSnapshot s = job.Snapshot();
    for (int i = 0; i < 500 && s.phase == SetupSnapshot::Phase::Running; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        s = job.Snapshot();
    }
    CHECK_MESSAGE(s.phase == SetupSnapshot::Phase::Done, (s.error_code + " " + s.error));
    CHECK(processes.last.args.at(0) == "--set-root");
    CHECK(fs::path(processes.last.args.at(1)).lexically_normal() == (dir / "game-files").lexically_normal());
    CHECK(fs::exists(dir / "game-files" / "TRACKS" / "L4RA.BUN"));
    CHECK_FALSE(fs::exists(dir / "game-files" / "old.bun"));
    CHECK_FALSE(fs::exists(cache));
}
