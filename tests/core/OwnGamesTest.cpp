// The player's own games: kept, read back, played as they said, and gone; and SteamGridDB's answers, whose pictures they wear.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>

#include "core/games/Accent.h"
#include "core/games/GameCommands.h"
#include "core/games/GameLibrary.h"
#include "core/games/GameSettings.h"
#include "core/games/GameShelf.h"
#include "core/games/OwnGames.h"
#include "core/games/SetupPlanner.h"
#include "core/games/SteamGridDb.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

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

// A recomp's folder with a program, and the game made of it.
OwnGame Ship(const fs::path &dir) {
    Touch(dir / "game" / "bin" / "ship.exe");
    OwnGame game;
    game.name = "Ship: Of Harkinian!";
    game.folder = dir / "game";
    game.program = dir / "game" / "bin" / "ship.exe";
    game.arguments = {"--full", "two words"};
    game.accent = "#12AB34";
    return game;
}

template <class Done> void Wait(Done &&done) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

} // namespace

TEST_CASE("arguments typed on a line are words, and come back as typed") {
    using Words = std::vector<std::string>;
    CHECK(SplitArguments("").empty());
    CHECK(SplitArguments("  -a   --b=c ") == Words{"-a", "--b=c"});
    CHECK(SplitArguments(R"(--rom "C:\My Games\a.z64" -x)") == Words{"--rom", R"(C:\My Games\a.z64)", "-x"});
    CHECK(SplitArguments(R"(--name=\"q\" "")") == Words{R"(--name="q")", ""});
    for (const Words &words : {Words{"-a"}, Words{"a b", "", "c\"d"}, Words{R"(C:\x y\z)"}}) CHECK(SplitArguments(JoinArguments(words)) == words);
}

TEST_CASE("a colour's code is taken with or without its sign") {
    CHECK(ColourCode(" 8a6bff ") == "#8A6BFF");
    CHECK(ColourCode("#012345") == "#012345");
    for (const char *bad : {"", "#12", "red", "#12345G", "#1234567"}) CHECK(ColourCode(bad).empty());
}

TEST_CASE("the player's own game is kept as a pack, read back, and removed") {
    const fs::path dir = Fresh("own-games");
    const OwnGames own(dir / "own");
    OwnGame game = Ship(dir);
    game.id = own.NewId(game.name);
    CHECK(game.id == "own-ship-of-harkinian");
    CHECK(own.NewId("ゼルダ") == "own-game");
    REQUIRE(own.Save(game, {{"cover", "\x89PNG1"}, {"hero", "\xFF\xD8jpeg"}}));
    CHECK(own.NewId(game.name) == "own-ship-of-harkinian-2");
    CHECK(own.NewId("x").size() < 40);

    PackSet packs;
    own.AddTo(packs, {{game.id, game.folder}, {"own-not-there", game.folder}, {"mkw", game.folder}});
    REQUIRE(packs.Games().size() == 1);
    CHECK(packs.Art(game.id, "cover") == "\x89PNG1");
    CHECK(packs.Art(game.id, "hero") == "\xFF\xD8jpeg");
    const BuiltInCatalog catalog(packs.Files());
    const GameDescriptor *kept = catalog.Find(game.id);
    REQUIRE(kept);
    CHECK(kept->Name() == game.name);
    CHECK(kept->infinity.own);
    CHECK(kept->infinity.accent == 0xFF12AB34);
    CHECK_FALSE(catalog.FindByRepo("own/" + game.id));

    const auto read = own.Read(game.id, game.folder);
    REQUIRE(read);
    CHECK(read->name == game.name);
    CHECK(read->program == game.program.lexically_normal());
    CHECK(read->arguments == game.arguments);
    CHECK(read->accent == game.accent);

    // changed: a picture replaced by another kind of file, one taken away, one left
    REQUIRE(own.Save(game, {{"cover", "\xFF\xD8new"}, {"hero", ""}, {"logo", "\x89PNG2"}}));
    PackSet again;
    own.AddTo(again, {{game.id, game.folder}});
    CHECK(again.Art(game.id, "cover") == "\xFF\xD8new");
    CHECK(again.Art(game.id, "hero").empty());
    CHECK(again.Art(game.id, "logo") == "\x89PNG2");

    OwnGame foreign = game;
    foreign.id = "mkw"; // never over a game that is not one of them
    CHECK_FALSE(own.Save(foreign, {}));
    own.Remove("../game");
    CHECK(fs::exists(game.program));
    own.Remove(game.id);
    CHECK_FALSE(fs::exists(dir / "own" / game.id));
    CHECK(fs::exists(game.program)); // the recomp is the player's
}

TEST_CASE("the player's own game starts as they said, whatever its folder says, and is told of no launcher") {
    const fs::path dir = Fresh("own-start");
    const OwnGames own(dir / "own");
    OwnGame game = Ship(dir);
    Touch(game.folder / "recomplauncher.json", R"({"format":1,"name":"T","repo":"a/b","start":{"program":["other.exe"]},"prepare":{"program":["setup.exe"],"done":["never"]}})");
    game.id = own.NewId(game.name);
    REQUIRE(own.Save(game, {}));
    PackSet packs;
    own.AddTo(packs, {{game.id, game.folder}});
    const BuiltInCatalog catalog(packs.Files());
    const InstallFacts facts = InspectInstall(*catalog.Find(game.id), game.folder, {}, "some/repo");
    CHECK(facts.installed);
    CHECK(facts.set_up);
    CHECK(facts.accepted);
    CHECK_FALSE(facts.needs_swap);
    std::string error;
    LaunchContext context;
    context.env = {{"INFINITY_IDENTITY", "x"}};
    const auto spec = BuildStartCommand(facts, context, &error);
    REQUIRE(spec);
    CHECK(fs::path(spec->program) == fs::absolute(game.program).lexically_normal());
    CHECK(spec->args == game.arguments);
    CHECK(spec->env.empty());
    CHECK_FALSE(fs::exists(game.folder / "recompdata"));

    HostFacts host;
    host.platform = Platform::WindowsX64;
    CHECK(PlanSetup(facts, host, false).Empty());
    CHECK(PlanSetup(facts, host, false).blocker.empty());
    fs::remove(game.program);
    const InstallFacts gone = InspectInstall(*catalog.Find(game.id), game.folder);
    CHECK_FALSE(gone.installed);
    CHECK(PlanSetup(gone, host, true).blocker == "own-program");
}

TEST_CASE("the player's own game that is removed asks for the games to be put together again") {
    const fs::path dir = Fresh("own-library");
    const OwnGames own(dir / "own");
    OwnGame game = Ship(dir);
    game.id = own.NewId(game.name);
    REQUIRE(own.Save(game, {}));
    PackSet packs;
    own.AddTo(packs, {{game.id, game.folder}});
    const BuiltInCatalog catalog(packs.Files());
    JsonLibraryStore store(dir / "library.json");
    GameLibrary library(catalog, store, {});
    library.Refresh();
    CHECK(ArrangeShelf(catalog, library.Games(), library.Found(), "").empty());
    LibraryEntry entry;
    entry.game_id = game.id, entry.install = game.folder, entry.origin = LibraryEntry::Origin::Folder;
    REQUIRE(library.Add(entry));
    REQUIRE(library.Find(game.id));
    CHECK(library.Find(game.id)->ReadyToPlay());
    CHECK(ArrangeShelf(catalog, library.Games(), library.Found(), "").size() == 1);
    CHECK_FALSE(library.Switched({}));
    CHECK(library.Remove(game.id));
    CHECK(library.Switched({}));
    CHECK(library.Games().empty());
}

TEST_CASE("a recomp's folder with one program is known to start with it") {
    const fs::path dir = Fresh("own-program");
    CHECK(OnlyProgram(dir).empty());
    CHECK(OnlyProgram(dir / "nowhere").empty());
    Touch(dir / "Game.exe");
    Touch(dir / "unins000.exe");
    Touch(dir / "readme.txt");
    CHECK(OnlyProgram(dir) == dir / "Game.exe");
    Touch(dir / "Tool.exe");
    CHECK(OnlyProgram(dir).empty());
}

TEST_CASE("SteamGridDB: what is asked, and what is taken of its answers") {
    CHECK(SteamGridDbSearchUrl("Zelda & co/2") == "https://www.steamgriddb.com/api/v2/search/autocomplete/Zelda%20%26%20co%202");
    CHECK(SteamGridDbPicturesUrl(7, ArtPart::Cover, 1).starts_with("https://www.steamgriddb.com/api/v2/grids/game/7?"));
    for (const ArtPart part : kArtParts) {
        const std::string url = SteamGridDbPicturesUrl(7, part, 0);
        CHECK(url.find("nsfw=false") != std::string::npos);
        CHECK(url.find("webp") == std::string::npos);
    }

    ArtGames games;
    REQUIRE(ParseSteamGridDbGames(R"({"success":true,"data":[{"id":5,"name":"One","release_date":915148800},{"id":6,"name":"Two","release_date":null},{"id":0,"name":"x"}]})", games));
    REQUIRE(games.games.size() == 2);
    CHECK(games.games[0].year == 1999);
    CHECK(games.games[1].year == 0);
    CHECK_FALSE(ParseSteamGridDbGames(R"({"success":false,"errors":["no"]})", games));
    CHECK_FALSE(ParseSteamGridDbGames("<html>", games));

    const auto picture = [](const std::string &rest) {
        return R"({"id":1,"width":600,"height":900,"url":"https://cdn2.steamgriddb.com/grid/a.png","thumb":"https://cdn2.steamgriddb.com/thumb/a.jpg","author":{"name":"Ann"})" + rest + "}";
    };
    ArtPictures pictures;
    REQUIRE(ParseSteamGridDbPictures(R"({"success":true,"page":0,"total":101,"limit":50,"data":[)" + picture("") + "," + picture(R"(,"nsfw":true)") + "," + picture(R"(,"humor":true)") + "," +
                                         picture(R"(,"epilepsy":true)") + R"(,{"id":2,"width":600,"height":900,"url":"https://evil.com/a.png","thumb":"https://cdn2.steamgriddb.com/a.png"},)" +
                                         R"({"id":3,"width":9000,"height":9000,"url":"https://cdn2.steamgriddb.com/a.png","thumb":"https://cdn2.steamgriddb.com/a.png"}]})",
                                     pictures));
    CHECK(pictures.pages == 3);
    REQUIRE(pictures.pictures.size() == 1);
    CHECK(pictures.pictures[0].author == "Ann");

    CHECK(IsSteamGridDbPicture("https://cdn2.steamgriddb.com/grid/a.png"));
    for (const char *bad : {"http://cdn2.steamgriddb.com/a.png", "https://steamgriddb.com.evil.com/a.png", "https://evil.com/x.steamgriddb.com/a.png", "https://a@cdn2.steamgriddb.com/a.png",
                            "https://cdn2.steamgriddb.com/a.webp", "https://evilsteamgriddb.com/a.png", "https://cdn2.steamgriddb.com/../a.png", "https://evil.com:1.steamgriddb.com/a.png", ""}) {
        CAPTURE(bad);
        CHECK_FALSE(IsSteamGridDbPicture(bad));
    }
}

TEST_CASE("SteamGridDB is asked on a thread of its own, its answers kept, and not at all without a key") {
    std::atomic<int> asked{0}, status{200};
    const auto fetch = [&](const std::string &url) {
        ++asked;
        if (url.find("/search/") == std::string::npos) return SteamGridDb::Answer{status, R"({"success":true,"total":0,"limit":50,"data":[]})"};
        return SteamGridDb::Answer{status, R"({"success":true,"data":[{"id":5,"name":"One"}]})"};
    };
    SteamGridDb none("", fetch);
    CHECK_FALSE(none.Available());
    none.Search("one"), none.Look(5, ArtPart::Cover, 0);
    CHECK(none.Found().state == ArtState::Idle);
    CHECK(none.Pictures().state == ArtState::Idle);

    SteamGridDb source("key", fetch);
    source.Search("one");
    Wait([&] { return source.Found().state != ArtState::Loading; });
    CHECK(source.Found().state == ArtState::Ready);
    CHECK(source.Found().games.size() == 1);
    source.Look(5, ArtPart::Logo, 0);
    Wait([&] { return source.Pictures().state != ArtState::Loading; });
    CHECK(source.Pictures().state == ArtState::Ready);
    CHECK(source.Pictures().part == ArtPart::Logo);
    CHECK(asked == 2);
    source.Search("one");
    Wait([&] { return source.Found().state != ArtState::Loading; });
    CHECK(source.Found().state == ArtState::Ready);
    CHECK(asked == 2);
    status = 429;
    source.Search("two");
    Wait([&] { return source.Found().state != ArtState::Loading; });
    CHECK(source.Found().state == ArtState::Failed);
    CHECK(source.Found().error == "busy");
}

TEST_CASE("a picture's colour is the one it has the most of, light enough to read; black and white have none") {
    std::vector<uint8_t> rgba(100 * 100 * 4, 255);
    const auto paint = [&](int from, int to, uint8_t r, uint8_t g, uint8_t b) {
        for (int i = from * 400; i < to * 400; i += 4) rgba[static_cast<size_t>(i)] = r, rgba[static_cast<size_t>(i) + 1] = g, rgba[static_cast<size_t>(i) + 2] = b;
    };
    CHECK(AccentOf(rgba.data(), 100, 100, 400) == 0);
    paint(0, 60, 220, 120, 40), paint(60, 70, 40, 80, 220);
    const uint32_t orange = AccentOf(rgba.data(), 100, 100, 400);
    CHECK((orange >> 16 & 255) == 220);
    CHECK((orange & 255) == 40);
    paint(0, 100, 20, 20, 120);
    const uint32_t dark = AccentOf(rgba.data(), 100, 100, 400);
    CHECK((dark >> 16 & 255) > 60); // lifted
    CHECK((dark & 255) > (dark >> 16 & 255));
    CHECK(AccentOf(nullptr, 0, 0, 0) == 0);
}

namespace {

// A folder whose recomplauncher.json says all there is to say, and the game the player made of it, by it.
OwnGame Told(const fs::path &dir, const std::string &manifest) {
    OwnGame game = Ship(dir);
    Touch(game.folder / "recomplauncher.json", manifest);
    game.id = "own-told";
    game.guided = true;
    return game;
}

struct Loaded {
    PackSet packs;
    std::unique_ptr<BuiltInCatalog> catalog;
    const GameDescriptor *game = nullptr;
};
Loaded Load(const fs::path &dir, const OwnGame &game) {
    const OwnGames own(dir / "own");
    REQUIRE(own.Save(game, {}));
    Loaded out;
    own.AddTo(out.packs, {{game.id, game.folder}});
    out.catalog = std::make_unique<BuiltInCatalog>(out.packs.Files());
    out.game = out.catalog->Find(game.id);
    REQUIRE(out.game);
    return out;
}

std::string Text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

HostFacts Windows() {
    HostFacts host;
    host.platform = Platform::WindowsX64;
    return host;
}

constexpr const char *kTold = R"({
  "format": 1, "name": "Theirs", "repo": "them/ship",
  "inputs": [{ "id": "game", "label": "Your disc", "formats": [{ "type": "file", "extensions": ["iso"] }] }],
  "start": { "program": ["other.exe", "bin/ship.exe"], "args": ["--theirs"], "env": { "SHIP_DATA": "{data}/x" } },
  "prepare": { "program": ["bin/ship.exe"], "args": ["--game={input:game}"], "done": ["{data}/built.pak"] },
  "config": [{ "format": "ini", "file": "{data}/ship.ini", "always": { "launcher": "1" } }],
  "settings": [{ "id": "vsync", "label": "V-Sync", "choices": [{ "label": "On", "set": { "vsync": "1" } }], "defaults": { "vsync": "1" } }],
  "exit_codes": { "7": "No disc" },
  "saves": ["{data}/saves"]
})";

} // namespace

TEST_CASE("a guided game of the player's own is what its folder's manifest says, with their name, program and arguments") {
    const fs::path dir = Fresh("own-guided");
    const OwnGame game = Told(dir, kTold);
    const Loaded loaded = Load(dir, game);
    const RecompManifest &m = loaded.game->manifest;
    CHECK(loaded.game->infinity.guided);
    CHECK(loaded.game->Name() == game.name);
    CHECK(m.repo == "own/own-told"); // never taken for the recomp it is: Infinity's games are found by theirs
    CHECK(m.start.program == std::vector<std::string>{"bin/ship.exe", "other.exe"});
    CHECK(m.start.args == game.arguments);
    CHECK(m.start.env.at("SHIP_DATA") == "{data}/x");
    CHECK(m.prepare);
    CHECK(m.settings.size() == 1);
    CHECK(HasSettings(m));
    CHECK(GameSettings::Load(m, Placeholders(game.folder), {}, nullptr)->Views().size() == 1);
    CHECK(m.exit_codes.at("7") == "No disc");
    CHECK(Text(game.folder / "recomplauncher.json") == kTold); // the folder is the player's
    const auto read = OwnGames(dir / "own").Read(game.id, game.folder);
    REQUIRE(read);
    CHECK(read->guided);
    CHECK(read->arguments == game.arguments);

    // not set up: its own setup makes it, from the player's copy
    InstallFacts facts = InspectInstall(*loaded.game, game.folder);
    CHECK(facts.installed);
    CHECK_FALSE(facts.set_up);
    SetupPlan plan = PlanSetup(facts, Windows(), false);
    CHECK(plan.build);
    CHECK(plan.needs_copy);
    CHECK(plan.blocker.empty());
    CHECK_FALSE(plan.package);
    Touch(game.folder / "recompdata" / "built.pak");
    facts = InspectInstall(*loaded.game, game.folder);
    CHECK(facts.set_up);
    CHECK(PlanSetup(facts, Windows(), false).Empty());

    // started as Recomp Launcher starts it, with nothing of the network's
    LaunchContext context;
    context.env = {{"INFINITY_IDENTITY", "x"}};
    context.pad = "xbox";
    std::string error;
    const auto spec = BuildStartCommand(facts, context, &error);
    REQUIRE(spec);
    CHECK(spec->env.at("RECOMPLAUNCHER") == "1");
    CHECK(spec->env.at("RECOMPLAUNCHER_PAD") == "xbox");
    CHECK(fs::path(spec->env.at("RECOMPLAUNCHER_DATA")) == fs::absolute(game.folder / "recompdata").lexically_normal());
    CHECK(spec->env.contains("SHIP_DATA"));
    CHECK_FALSE(spec->env.contains("INFINITY_LAUNCHER"));
    CHECK_FALSE(spec->env.contains("INFINITY_IDENTITY"));
}

TEST_CASE("a guided game whose folder has no manifest that can be read is as the player said") {
    for (const char *text : {"", "{ broken", R"({"format":2,"name":"T","repo":"a/b","start":{"program":["x.exe"]}})"}) {
        CAPTURE(text);
        const fs::path dir = Fresh("own-unread");
        const OwnGame game = Told(dir, text);
        const Loaded loaded = Load(dir, game);
        CHECK_FALSE(loaded.game->infinity.guided);
        const InstallFacts facts = InspectInstall(*loaded.game, game.folder);
        CHECK(facts.set_up);
        const auto spec = BuildStartCommand(facts, {}, nullptr);
        REQUIRE(spec);
        CHECK(spec->env.empty());
        CHECK(spec->args == game.arguments);
        CHECK(OwnGames(dir / "own").Read(game.id, game.folder)->guided); // as they chose: it may come back
    }
}

TEST_CASE("the program a folder's manifest starts: one that is there, or one its setup is still to make") {
    const fs::path dir = Fresh("own-named");
    Touch(dir / "a.exe"), Touch(dir / "b.sh");
    RecompManifest m;
    m.start.program = {"b.sh", "a.exe"};
#if defined(_WIN32)
    CHECK(GuidedProgram(m, dir).filename() == "a.exe");
#else
    CHECK(GuidedProgram(m, dir).filename() == "b.sh");
#endif
    m.start.program = {"made.exe"};
    CHECK(GuidedProgram(m, dir).empty());
    m.prepare.emplace();
    CHECK(GuidedProgram(m, dir).filename() == "made.exe");
    CHECK_FALSE(FolderManifest(dir));
}

TEST_CASE("a TOML value a manifest writes with its quotes is written once, and known when it is read back") {
    const fs::path dir = Fresh("own-toml");
    const auto manifest = ParseRecompManifest(R"({"format":1,"name":"T","repo":"a/b","start":{"program":["x.exe"]},
        "config":[{"format":"toml","file":"{data}/x.toml","new":{"gpu":"\"xenos\"","sizes":"[1, 2]"},"always":{"n":"1"}}],
        "settings":[{"id":"gpu","label":"GPU","choices":[{"label":"A","set":{"gpu":"\"xenos\""}},{"label":"B","set":{"gpu":"\"vulkan\""}}],"defaults":{"gpu":"\"xenos\""}}]})", nullptr);
    REQUIRE(manifest);
    GameDescriptor game;
    game.manifest = *manifest;
    InstallFacts facts;
    facts.game = &game, facts.install = dir;
    REQUIRE(ApplyConfigRules(facts, nullptr));
    const fs::path file = dir / "recompdata" / "x.toml";
    CHECK(Text(file).find("gpu = \"xenos\"") != std::string::npos);
    CHECK(Text(file).find("sizes = [1, 2]") != std::string::npos);
    auto settings = GameSettings::Load(facts, nullptr);
    REQUIRE(settings);
    CHECK(settings->Views().front().choice == 0);
    settings->Choose("gpu", 1);
    REQUIRE(settings->Save(nullptr));
    CHECK(Text(file).find("gpu = \"vulkan\"") != std::string::npos);
    CHECK(GameSettings::Load(facts, nullptr)->Views().front().choice == 1);
}

TEST_CASE("the files a guided game reads each time it starts are asked for once, and told to it") {
    const fs::path dir = Fresh("own-reads");
    OwnGame game = Told(dir, R"({"format":1,"name":"T","repo":"a/b",
        "inputs":[{"id":"game","label":"Disc","formats":[{"type":"file","extensions":["iso"]}]},{"id":"dlc","label":"DLC","optional":true,"formats":[{"type":"folder"}]}],
        "start":{"program":["bin/ship.exe"]},
        "config":[{"format":"toml","file":"{data}/ship.toml","game_path":"iso"}]})");
    game.arguments = {"--iso={input:game}", "--dlc={input:dlc}", "-x"};
    const Loaded loaded = Load(dir, game);
    CHECK(loaded.game->infinity.reads_copy);
    InstallFacts facts = InspectInstall(*loaded.game, game.folder);
    GiveFiles(facts, {}, {});
    CHECK(facts.set_up);
    CHECK(facts.wants_files);
    const SetupPlan plan = PlanSetup(facts, Windows(), false);
    CHECK(plan.pick_files);
    CHECK(plan.needs_copy);
    CHECK_FALSE(plan.build);
    CHECK_FALSE(plan.Empty());

    const fs::path iso = dir / "my disc.iso";
    GiveFiles(facts, iso, {});
    CHECK(facts.wants_files); // it is not there
    Touch(iso);
    GiveFiles(facts, iso, {});
    CHECK_FALSE(facts.wants_files);
    CHECK(PlanSetup(facts, Windows(), false).Empty());
    const auto spec = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(spec);
    CHECK(spec->args == std::vector<std::string>{"--iso=" + platform::ToUtf8(iso), "-x"}); // the DLC they do not have is left out
    std::string error;
    REQUIRE(ApplyConfigRules(facts, &error));
    std::string path = platform::ToUtf8(iso), escaped;
    for (const char c : path) escaped += c == '\\' ? "\\\\" : std::string(1, c);
    const std::string written = Text(game.folder / "recompdata" / "ship.toml");
    CAPTURE(written);
    CHECK(written.find("iso = \"" + escaped + "\"") != std::string::npos);
}