#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include <miniz.h>

#include "OurGames.h"
#include "core/games/AppTexts.h"
#include "core/games/ApprovedMods.h"
#include "core/games/GamePacks.h"
#include "core/games/GameService.h"
#include "core/games/JsonRead.h"
#include "core/games/LiveLibrary.h"
#include "core/games/RecompSupport.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

std::string Hash(char c) { return std::string(64, c); }

std::string AssetJson(const std::string &repo, const std::string &name, char hash, const std::string &tag = "v1.0.0") {
    return R"({"repo":")" + repo + R"(","tag":")" + tag + R"(","name":")" + name + R"(","size":1,"avx2":false,"sha256":")" + Hash(hash) + "\"}";
}
std::string Packages(const std::string &repo, char hash) {
    return R"({"windows-x64":[)" + AssetJson(repo, "game-1.0.0-win.zip", hash) + R"(],"linux-x64":[)" + AssetJson(repo, "game-1.0.0-linux.zip", hash) + "]}";
}

const char *kRecomp = R"({"format":1,"name":"Kart","repo":"InfinityMP/kart","start":{"program":["kart.exe","kart"]},
  "prepare":{"program":["setup.exe"],"args":[],"done":["{install}/built.bin"]}})";

// An app's own manifest, whole: the network's Kart with its mod, somebody else's mod for the same recomp, a game of a studio's
// own, a recomp with its multiplayer built in.
const std::string kKart = R"({"format":1,"name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","launch_adapter":"kart-online","server_file":"{data}/server.json",
  "mastery":true,"known_repos":["old/kart"],"recomp":)" + std::string(kRecomp) + R"(,"packages":)" + Packages("InfinityMP/kart", '1') +
                          R"(,"mod":{"id":"kartmp","name":"KartMP","repo":"somebody/kartmp","needs_rebuild":true,"mods_dir":"{install}/mods","online":{"settings":"{data}/kartmp.ini"}}})";
const std::string kRacers = R"({"format":1,"name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","id":"other","server_game":"kartmp","app":"kartmp","launch_args":["x"],"track_records":true,
  "recomp":)" + std::string(kRecomp) + R"(,"packages":)" + Packages("InfinityMP/kart", '1') + R"(,"online_options":{"config":"{data}/racers.ini","settings":[]},
  "mod":{"id":"racers","name":"Racers","repo":"somebody/racersmp","mods_dir":"{install}/mods","app":"kartmp","version":"99","online":{"settings":"{data}/racers.ini"}}})";
const std::string kRacing = R"({"format":1,"name":"Racing","repo":"studio/racing","version":"0.5.0","server_game":"kartmp",
  "recomp":{"format":1,"name":"Racing","repo":"studio/racing","start":{"program":["racing.exe","racing"]}},"packages":)" + Packages("studio/racing", '5') + R"(,"mod":{"id":"racingmp","name":"RacingMP","repo":"studio/racingmp"}})";
const std::string kSmash = R"({"format":1,"name":"Smash","repo":"x/y","version":"0","files":{"windows-x64":{"strip":"*/"}},
  "recomp":{"format":1,"name":"Smash","repo":"somebody/smashmp","start":{"program":["smash.exe"]}}})";
// what this launcher does for those of them it had before the games came as apps
const FirstApps kFirst = {{"kartmp", "kart", "kartmp", "kart-online", 77}};

DescribedApp App(const std::string &app, const std::string &version, const std::string &manifest, bool listed = true) {
    DescribedApp a;
    a.build.app = app, a.build.name = app + "!", a.build.version = version, a.build.repo = "somebody/" + app, a.build.tag = "v" + version, a.build.authors = "Ann, Bob", a.build.developer = "Ann", a.build.trusted = true;
    a.build.files = {{"windows-x64", app + "-win.zip", 10, Hash('a')}, {"linux-x64", app + "-linux.zip", 11, Hash('b')}};
    a.build.entry = app + version, a.build.steamgriddb = 77; // Kart's, and of the other games the tests have
    for (const auto &[name, number] : std::map<std::string, uint64_t>{{"Racing", 78}, {"Smash", 79}, {"Court", 80}})
        if (json::Str(json::Doc(manifest).Root(), "name") == name) a.build.steamgriddb = number;
    a.manifest = manifest, a.listed = listed;
    return a;
}

LiveLibrary Merge(const std::vector<DescribedApp> &apps, const GameApps &mine = {}) {
    static const PackSet none;
    return MergeLive(none, apps, mine, kFirst);
}

InfinityProfile Profile(const LiveLibrary &live, std::string_view game) {
    const GamePack *pack = live.packs.Find(game);
    REQUIRE(pack);
    std::string error;
    auto p = ParseInfinityProfile(pack->files.infinity_json, &error);
    REQUIRE_MESSAGE(p, error);
    return *p;
}

std::string Changed(std::string text, const std::string &from, const std::string &to) {
    const size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

std::string WhyLeft(const LiveLibrary &live, std::string_view app) {
    for (const auto &[left, why] : live.left_out)
        if (left == app) return why;
    return {};
}

} // namespace

TEST_CASE("live library: the games are the apps', each as its app describes it") {
    CHECK(Merge({}).packs.Games().empty());
    const LiveLibrary live = Merge({App("kartmp", "2.0.0", kKart), App("racingmp", "1.0.0", kRacing)});
    CHECK(live.left_out.empty());
    REQUIRE(live.packs.Games().size() == 2);
    CHECK((live.packs.Games()[0].id == "kart" && live.packs.Games()[1].id == "sgdb-78"));
    const InfinityProfile p = Profile(live, "kart");
    CHECK((p.id == "kart" && p.name == "Kart" && p.repo == "InfinityMP/kart" && p.version == "1.0.0" && p.fixed && p.mastery && !p.server_file.empty()));
    CHECK(p.known_repos == std::vector<std::string>{"old/kart"});
    CHECK(p.PackageFor(Platform::WindowsX64)->assets.front().sha256 == Hash('1'));
    CHECK((p.server_game == "kartmp" && p.App() == "kartmp" && p.app.empty()));
    REQUIRE(p.mod);
    CHECK((p.mod->id == "kartmp" && p.mod->app == "kartmp" && p.mod->version == "2.0.0" && p.mod->asset.repo == "somebody/kartmp" && p.mod->asset.sha256 == Hash('a')));
    CHECK_FALSE(OwnMod(*p.mod));
    CHECK(live.packs.Find("kart")->files.recomplauncher_json.find("built.bin") != std::string_view::npos);
    CHECK((live.described_by.at("kart") == "kartmp" && live.steamgriddb.at("sgdb-78") == 78));
    REQUIRE(live.options.at("kart").size() == 1);
    CHECK((live.options.at("kart")[0].app == "kartmp" && live.options.at("kart")[0].name == "KartMP" && live.options.at("kart")[0].author == "somebody" && live.options.at("kart")[0].in_use));
}

TEST_CASE("live library: an app goes by its recomp, with its mod's name where it has one, and a recomp is by the owner of its repository") {
    const auto first = [](const DescribedApp &a) {
        const LiveLibrary live = Merge({a});
        REQUIRE((live.options.size() == 1 && live.options.begin()->second.size() == 1));
        return live.options.begin()->second.front();
    };
    const std::string its = json::Str(json::Doc(kRecomp).Root(), "name");
    const ModOption mod = first(App("kartmp", "2.0.0", kKart));
    CHECK((mod.name == "KartMP" && mod.recomp_name == its && mod.Recomp() == its && mod.Title() == its + " + KartMP"));
    CHECK((mod.author == "somebody" && mod.RecompAuthor() == "InfinityMP"));
    // a recomp in the release of its app, and one that somebody else releases: that one has its own name, not the app's
    const ModOption own = first(App("smashmp", "1.4.0", kSmash));
    CHECK((own.name == "smashmp!" && own.recomp_name.empty() && own.Title() == "smashmp!" && own.author == "somebody" && own.RecompAuthor() == "somebody"));
    const auto from = [](const char *repo) { return Changed(kSmash, "\"files\":{\"windows-x64\":{\"strip\":\"*/\"}}", "\"packages\":" + Packages(repo, '1')); };
    DescribedApp theirs = App("courtmp", "1.0.0", from("ann/court"));
    std::erase_if(theirs.build.files, [](const ApprovedFile &f) { return f.system != "manifest"; });
    const ModOption other = first(theirs);
    CHECK((other.name == "Smash" && other.recomp_name.empty() && other.Title() == "Smash" && other.author == "ann"));
    // from another repository, another author: whoever's build of it is installed
    theirs.manifest = from("bob/court");
    CHECK(first(theirs).author == "bob");
    // whoever put it on Infinity: the files are still the other one's
    theirs.build.trusted = false, theirs.build.developer = "Eve";
    CHECK((first(theirs).author == "bob" && first(theirs).developer == "Eve"));
}

TEST_CASE("live library: the mods of one recomp are one game to choose from") {
    const std::vector<DescribedApp> apps = {App("kartmp", "2.0.0", kKart), App("racersmp", "1.2.0", kRacers)};
    LiveLibrary live = Merge(apps);
    REQUIRE(live.packs.Games().size() == 1);
    CHECK(Profile(live, "kart").mod->app == "kartmp"); // a new player's: the first on the list
    REQUIRE(live.options.at("kart").size() == 2);
    CHECK((live.options.at("kart")[1].app == "racersmp" && live.options.at("kart")[1].name == "Racers" && !live.options.at("kart")[1].in_use));

    live = Merge(apps, {{"kart", "racersmp"}});
    CHECK((live.options.at("kart")[1].in_use && live.described_by.at("kart") == "racersmp"));
    const InfinityProfile p = Profile(live, "kart");
    REQUIRE(p.mod);
    // whose it is, not as it says
    CHECK((p.id == "kart" && p.server_game == "racersmp" && p.App() == "racersmp" && p.app.empty()));
    CHECK((p.mod->id == "racers" && p.mod->app == "racersmp" && p.mod->version == "1.2.0" && p.mod->asset.repo == "somebody/racersmp"));
    CHECK((p.launch_adapter.empty() && p.server_file.empty() && !p.mastery && p.track_records));

    // two apps with one folder: the first, but for the player who has the other
    const std::vector<DescribedApp> two = {App("kartmp", "2.0.0", kKart), App("racersmp", "1.0.0", kRacers), App("others", "1.0.0", kRacers)};
    live = Merge(two);
    CHECK((live.options.at("kart").size() == 2 && live.options.at("kart")[1].app == "racersmp"));
    CHECK(WhyLeft(live, "others").find("\"racers\"") != std::string::npos);
    live = Merge(two, {{"kart", "others"}});
    CHECK((live.options.at("kart").size() == 2 && live.options.at("kart")[1].app == "others" && live.options.at("kart")[1].in_use));

    // each mod waits in a folder of its own when another is played
    GameDescriptor game;
    InstallFacts facts;
    facts.game = &game, facts.install = "x", game.infinity.mod.emplace().id = "kartmp";
    CHECK(AwayFolder(facts).filename() == "kartmp");
    game.infinity.mod->app = "kartmp", game.infinity.mod->adopts = true;
    CHECK(AwayFolder(facts).filename() == "kartmp");
    game.infinity.mod->app = "racersmp", game.infinity.mod->adopts = false;
    CHECK(AwayFolder(facts).filename() == "racersmp.kartmp");
}

TEST_CASE("live library: the apps of one number on SteamGridDB are one game, whatever their recomps") {
    const auto numbered = [](DescribedApp a, uint64_t number) { return a.build.steamgriddb = number, a; };
    // a mod with another recomp, with the folder the first one's has: they are in two installs
    const std::string elsewhere = Changed(Changed(kRacers, "\"repo\":\"InfinityMP/kart\",\"version\"", "\"repo\":\"ann/kart\",\"version\""), Packages("InfinityMP/kart", '1'), Packages("ann/kart", '2'));
    const std::vector<DescribedApp> apps = {numbered(App("smashmp", "1.4.0", kSmash), 5), numbered(App("racersmp", "1.0.0", kRacers), 5), numbered(App("annmp", "1.0.0", elsewhere), 5), numbered(App("smashtoo", "2.0.0", kSmash), 5)};
    LiveLibrary live = Merge(apps);
    CHECK(live.left_out.empty());
    REQUIRE((live.packs.Games().size() == 1 && live.packs.Games()[0].id == "sgdb-5"));
    CHECK((live.steamgriddb.at("sgdb-5") == 5 && live.described_by.at("sgdb-5") == "smashmp")); // a new player's: the first on the list
    const std::vector<ModOption> &options = live.options.at("sgdb-5");
    REQUIRE(options.size() == 4);
    CHECK((options[0].name == "smashmp!" && options[0].repo == "somebody/smashmp" && options[0].recomp == "app:smashmp" && options[3].recomp == "app:smashtoo"));
    CHECK((options[1].name == "Racers" && options[1].recomp == "infinitymp/kart" && options[2].recomp == "ann/kart"));
    live = Merge(apps, {{"sgdb-5", "annmp"}});
    const InfinityProfile p = Profile(live, "sgdb-5");
    CHECK((p.App() == "annmp" && p.repo == "ann/kart" && p.name == "Kart" && p.folder == "annmp"));
    // a game from before has its name still, and any other app of its number joins it; "game" says nothing
    live = Merge({numbered(App("annmp", "1.0.0", Changed(elsewhere, "\"format\":1", "\"format\":1,\"game\":\"smash\"")), 77), App("kartmp", "2.0.0", kKart)});
    REQUIRE((live.packs.Games().size() == 1 && live.packs.Find("kart")));
    CHECK((live.options.at("kart").size() == 2 && live.described_by.at("kart") == "annmp"));
    // without a number an app is alone, and one from before is what it was
    live = Merge({numbered(App("annmp", "1.0.0", elsewhere), 0), numbered(App("racersmp", "1.0.0", kRacers), 0), numbered(App("kartmp", "2.0.0", kKart), 0)});
    CHECK((live.packs.Games().size() == 3 && live.packs.Find("app-annmp") && live.packs.Find("app-racersmp") && live.packs.Find("kart") && live.steamgriddb.empty()));
    // a number put right: the player's game goes on under its name
    live = Merge({numbered(App("annmp", "1.0.0", elsewhere), 6)}, {{"sgdb-5", "annmp"}});
    CHECK((live.packs.Find("sgdb-5") && live.steamgriddb.at("sgdb-5") == 6));
    live = Merge({numbered(App("kartmp", "2.0.0", kKart), 6), numbered(App("annmp", "1.0.0", elsewhere), 6)});
    CHECK((live.packs.Games().size() == 1 && live.options.at("kart").size() == 2));
    // the app of an install aside is there though it is no longer listed
    DescribedApp gone = numbered(App("annmp", "1.0.0", elsewhere, false), 77);
    const PackSet none;
    CHECK(MergeLive(none, {App("kartmp", "2.0.0", kKart), gone}, {}, kFirst).options.at("kart").size() == 1);
    LibraryEntry mine, other;
    mine.game_id = other.game_id = "kart", other.aside = "annmp", other.recomp = "ann/kart";
    CHECK(MergeLive(none, {App("kartmp", "2.0.0", kKart), gone}, {}, kFirst, {other}).options.at("kart").size() == 2);
    // the app a game is played with is not there at all: another one for the recomp that is installed, else the game waits
    mine.game_id = "sgdb-5", mine.recomp = "ann/kart";
    const GameApps lost = {{"sgdb-5", "lostmp"}};
    CHECK(MergeLive(none, apps, lost, kFirst, {mine}).described_by.at("sgdb-5") == "annmp");
    mine.recomp = "app:lostmp";
    CHECK(MergeLive(none, apps, lost, kFirst, {mine}).packs.Find("sgdb-5") == nullptr);
    mine.recomp.clear();
    CHECK(MergeLive(none, apps, lost, kFirst, {mine}).packs.Find("sgdb-5") == nullptr); // nobody can tell which
    CHECK(MergeLive(none, apps, lost, kFirst, {}).described_by.at("sgdb-5") == "smashmp"); // nothing is installed
}

TEST_CASE("live library: what the launcher does for the apps it had before, it does for no other") {
    const InfinityProfile own = Profile(Merge({App("kartmp", "2.0.0", kKart)}), "kart");
    CHECK((own.launch_adapter == "kart-online" && own.mod->adopts && own.mod->online->secret_key == "pin")); // the player's account, as it was
    CHECK(WhyLeft(Merge({App("fakemp", "1.0.0", kKart)}), "fakemp").find("launch_adapter") != std::string::npos);
    const std::string plain = Changed(kKart, "\"launch_adapter\":\"kart-online\",", "");
    for (const DescribedApp &other : {App("fakemp", "1.0.0", plain), App("kartmp", "1.0.0", Changed(plain, "\"id\":\"kartmp\"", "\"id\":\"kartmp2\""))}) {
        const InfinityProfile p = Profile(Merge({other}), "kart");
        CHECK_FALSE(p.mod->adopts);
        REQUIRE(p.mod->online);
        CHECK((p.mod->online->secret_key.empty() && p.mod->online->store_key.empty() && p.mod->online->consent_key.empty() && p.mod->online->discord_key.empty()));
    }
}

TEST_CASE("live library: a player's games from before are their apps' now") {
    const FirstApps first = {{"kartmp", "kart", "kartmp", "", 0}, {"smashmp", "smash", "", "smash-online", 0}};
    LibraryEntry kart, smash, gone, racing;
    kart.game_id = "kart", smash.game_id = "smash", gone.game_id = "smash", gone.gone = true, racing.game_id = "racing";
    CHECK(PlayedWith({}, {kart, smash, racing}, first) == GameApps{{"kart", "kartmp"}, {"smash", "smashmp"}});
    CHECK(PlayedWith({{"kart", "racersmp"}, {"smash", ""}}, {kart, smash}, first) == GameApps{{"kart", "racersmp"}, {"smash", "smashmp"}});
    CHECK(PlayedWith({}, {gone}, first).empty());
    // until its own app is there, the game waits: another's mod is neither shown nor remembered as the one it is played with
    const GameApps mine = PlayedWith({}, {kart}, kFirst);
    const DescribedApp racers = App("racersmp", "1.0.0", kRacers), own = App("kartmp", "2.0.0", kKart);
    const PackSet none;
    CHECK(MergeLive(none, {racers}, mine, kFirst).packs.Find("kart") == nullptr);
    CHECK(MergeLive(none, {racers, own}, mine, kFirst).described_by.at("kart") == "kartmp");
    CHECK(MergeLive(none, {racers}, {}, kFirst).described_by.at("kart") == "racersmp"); // a new player's
    CHECK(MergeLive(none, {racers}, {{"kart", "goneapp"}}, kFirst).described_by.at("kart") == "racersmp");
    // the table is of the games as their repository has them
    const BuiltInCatalog ours(infinity::app::EmbeddedGames());
    for (const FirstApp &f : AppsFromBefore()) {
        CAPTURE(f.app);
        const GameDescriptor *g = ours.Find(f.game);
        REQUIRE(g);
        CHECK((g->infinity.server_game == f.app && g->infinity.launch_adapter == f.adapter));
        CHECK((g->infinity.mod ? g->infinity.mod->id : std::string()) == f.mod);
        CHECK(f.steamgriddb > 0);
    }
    CHECK(static_cast<size_t>(std::count_if(ours.All().begin(), ours.All().end(), [](const GameDescriptor &g) { return g.infinity.stage != GameStage::Soon; })) == AppsFromBefore().size());
}

TEST_CASE("live library: an approved version does not bring newer ones along, nor another's recomp") {
    // it calls the recomp a build of its own, and names others' repositories as the same one's
    const std::string bold = Changed(kRacing, "\"version\":\"0.5.0\"", "\"version\":\"0.5.0\",\"channel\":\"fork\",\"known_repos\":[\"x/y\"],\"accepted_repos\":[\"InfinityMP/kart\"]");
    std::string ours = Changed(bold, "\"repo\":\"studio/racing\",\"tag\"", "\"repo\":\"InfinityMP/racing\",\"tag\"");
    for (const std::string &manifest : {bold, ours}) {
        const LiveLibrary live = Merge({App("racingmp", "1.0.0", manifest), App("kartmp", "2.0.0", kKart)});
        const InfinityProfile p = Profile(live, "sgdb-78");
        CHECK((p.fixed && p.fork && p.known_repos == std::vector<std::string>{"x/y"}));
        const BuiltInCatalog catalog(live.packs.Files());
        InstallFacts facts;
        facts.game = catalog.Find("sgdb-78"), facts.installed = true, facts.version = "0.5.0";
        REQUIRE(facts.game);
        CHECK_FALSE(OwnRecomp(facts));
        update::Release newer;
        newer.tag = "v0.6.0", newer.version = "0.6.0";
        CHECK_FALSE(AutoUpdate(facts, {}, HostFacts{}, newer));
        // an install of that other recomp is still the game's that is made of it
        CHECK(catalog.FindByRepo("InfinityMP/kart")->Id() == "kart");
        CHECK(catalog.FindByRepo("x/y")->Id() == "sgdb-78");
    }
}

TEST_CASE("live library: a manifest is read as the site that took it reads it") {
    std::ifstream in(fs::path(INFINITY_FIXTURES) / "manifests.json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const json::Doc file(text);
    yyjson_val *cases = json::Get(file.Root(), "cases"), *c;
    REQUIRE(yyjson_arr_size(cases) > 60);
    const PackSet library; // the launcher's own: nothing
    std::vector<DescribedApp> listed; // the apps those cases find on the list
    size_t i, n;
    yyjson_arr_foreach(json::Get(file.Root(), "listed"), i, n, c) listed.push_back(App(json::Str(c, "app"), "1.0.0", json::Str(c, "text")));
    CHECK(MergeLive(library, listed, {}).left_out.empty());
    yyjson_arr_foreach(cases, i, n, c) {
        const std::string wrong = CheckManifest(json::Str(c, "text"), listed, library, "2.0.0", json::Str(c, "app"), nullptr);
        CHECK_MESSAGE(wrong.empty() == json::Bool(c, "good"), json::Str(c, "what"), ": ", wrong);
    }
    std::string said;
    CHECK(CheckManifest("\xEF\xBB\xBF{}", listed, library, "2.0.0", "", &said).find("byte order mark") != std::string::npos);
    CHECK(CheckManifest(std::string(60000, '[') + std::string(60000, ']'), listed, library, "2.0.0", "", &said) != "");
    // without the app's id: what depends on it is said
    const std::string whole = R"({"format":1,"name":"G","launch_adapter":"mk8-online","recomp":{"format":1,"name":"G","start":{"program":["g"]}}})";
    CHECK(CheckManifest(whole, listed, library, "2.0.0", "", &said) == "");
    CHECK(said.find("the app \"deluxekartmp\" alone") != std::string::npos);
    CHECK(CheckManifest(whole, {}, library, "2.0.0", "", &said) == ""); // nor is it on the list yet
    CHECK(said.find("the app \"deluxekartmp\" alone") != std::string::npos);
    CHECK(CheckManifest(whole, {}, library, "2.0.0", "another", nullptr).find("launch_adapter") != std::string::npos);
}

TEST_CASE("live library: a whole recomp is installed from its app's approved files") {
    const InfinityProfile p = Profile(Merge({App("smashmp", "1.4.0", kSmash)}), "sgdb-79");
    CHECK((p.app == "smashmp" && p.App() == "smashmp" && p.version == "1.4.0" && p.repo == "somebody/smashmp" && !p.mod)); // the release's own, whatever it says
    const ReleaseAsset &a = p.PackageFor(Platform::WindowsX64)->assets.front();
    CHECK((a.sha256 == Hash('a') && a.strip == "*/" && a.tag == "v1.4.0" && a.repo == "somebody/smashmp"));
}

TEST_CASE("live library: an app no longer listed stays for who plays with it") {
    const std::vector<DescribedApp> gone = {App("racersmp", "1.0.0", kRacers), App("kartmp", "2.0.0", kKart, false), App("racingmp", "1.0.0", kRacing, false)};
    const LiveLibrary nobody = Merge(gone);
    REQUIRE(nobody.packs.Games().size() == 1);
    CHECK(Profile(nobody, "kart").mod->app == "racersmp");
    const LiveLibrary player = Merge(gone, {{"sgdb-78", "racingmp"}, {"kart", "kartmp"}});
    CHECK(player.packs.Find("sgdb-78"));
    CHECK((Profile(player, "kart").mod->app == "kartmp" && player.options.at("kart").size() == 2));
}

TEST_CASE("live library: a developer's game library in a folder comes first") {
    PackSet folder;
    folder.SetRevision(7);
    folder.Add({"kart", {kRecomp, R"({"id":"kart","name":"My Kart","repo":"me/kart"})"}, {}, {}});
    const LiveLibrary live = MergeLive(folder, {App("kartmp", "2.0.0", kKart), App("racingmp", "1.0.0", kRacing)}, {{"kart", "kartmp"}}, kFirst);
    REQUIRE(live.packs.Games().size() == 2);
    CHECK((live.packs.Revision() == 7 && live.packs.Games()[0].id == "kart" && live.packs.Games()[1].id == "sgdb-78"));
    CHECK((Profile(live, "kart").name == "My Kart" && !live.options.contains("kart")));
    CHECK(!WhyLeft(live, "kartmp").empty());
}

TEST_CASE("live library: what is wrong with a manifest is said") {
    const ApprovedBuild b = App("racersmp", "1.0.0", "").build;
    const auto why = [&](const std::string &manifest) {
        std::string said;
        return ReadableManifest(b, manifest, "2.0.0", &said) ? std::string() : said;
    };
    CHECK(why(kRacers) == "");
    CHECK(why(kRacing) == "");
    CHECK(why("[]") != "");
    CHECK(why("{") != "");
    CHECK(why(Changed(kRacers, "\"format\":1", "\"format\":2")).find("format") != std::string::npos);
    CHECK(why(Changed(kRacers, "\"format\":1", "\"format\":1,\"min_launcher\":\"2.0.1\"")) == "it needs launcher 2.0.1");
    CHECK(why(Changed(kRacers, "\"format\":1", "\"format\":1,\"min_launcher\":\"2.0.0\"")) == "");
    CHECK(why(Changed(kRacers, "\"format\":1", "\"format\":1,\"game\":[8]")) == ""); // from before: nobody reads it
    CHECK(why(Changed(kRacers, "\"racers\"", "\"../racers\"")).find("..") != std::string::npos);
    CHECK(why(Changed(kRacers, "{install}/mods", "{home}/mods")).find("mods_dir") != std::string::npos);
    CHECK(why(Changed(kRacers, "\"name\":\"Racers\",", "")).find("name") != std::string::npos);
    CHECK(why(Changed(kRacers, "\"repo\":\"somebody/racersmp\",", "")).find("the mod's own repository") != std::string::npos);
    CHECK(why(R"({"format":1,"game":"kart"})").find("recomp") != std::string::npos);
    CHECK(why(R"({"format":1,"game":"kart","mod":{"id":"a","name":"A","repo":"a/a"}})").find("for a mod too") != std::string::npos);
    CHECK(why(Changed(kRacing, "\"program\"", "\"programs\"")).find("recomp") != std::string::npos);
    CHECK(why(Changed(kRacing, "5555", "555")) != "");
    CHECK(why(kKart).find("launch_adapter") != std::string::npos);

    const PackSet none;
    std::string said;
    const std::vector<DescribedApp> listed = {App("racersmp", "1.0.0", kRacers)};
    CHECK(CheckManifest(Changed(kRacers, "\"racers\"", "\"faster\""), listed, none, "2.0.0", "", &said) == "");
    CHECK(said == "Racers, a mod for Kart");
    CHECK(CheckManifest(kRacing, listed, none, "2.0.0", "", &said) == "");
    CHECK(said == "RacingMP, a mod for Racing");
    CHECK(CheckManifest("{\n\"format\": 1,\n\"game\" 2}", {}, none, "2.0.0", "", &said).ends_with("line 3"));
    CHECK(CheckManifest(std::string(kMaxManifest + 1, ' '), {}, none, "2.0.0", "", &said).find("128 KB") != std::string::npos);
}

TEST_CASE("live library: what the recomp's own file names is a repository its installs may say they are of") {
    const std::string fork = Changed(kRacing, "\"recomp\":{\"format\":1,\"name\":\"Racing\",\"repo\":\"studio/racing\"", "\"recomp\":{\"format\":1,\"name\":\"Racing\",\"repo\":\"upstream/racing\"");
    const InfinityProfile p = Profile(Merge({App("racingmp", "1.0.0", fork)}), "sgdb-78");
    CHECK(p.repo == "studio/racing");
    CHECK(std::count(p.accepted_repos.begin(), p.accepted_repos.end(), "upstream/racing") == 1);
}

namespace {

// Signed with a key of no use by another program (Python's cryptography): racersmp's versions, each with its infinity.json.
const std::string kKey = "5kJRZRDeqRlCovSccJ7XzDGhBPLZBVEUwhexBUxcDhA";
const std::string kManifest10 = R"({"format":1,"game":"kart","name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","recomp":{"format":1,"name":"Kart","start":{"program":["kart"]}},"packages":{"windows-x64":[{"repo":"InfinityMP/kart","tag":"v1.0.0","name":"kart.zip","size":1,"sha256":"1111111111111111111111111111111111111111111111111111111111111111"}]},"mod":{"id":"racers","name":"Racers","repo":"somebody/racersmp","mods_dir":"{install}/mods"}})";
const std::string kManifest11 = R"({"format":1,"game":"kart","name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","track_records":true,"recomp":{"format":1,"name":"Kart","start":{"program":["kart"]}},"packages":{"windows-x64":[{"repo":"InfinityMP/kart","tag":"v1.0.0","name":"kart.zip","size":1,"sha256":"1111111111111111111111111111111111111111111111111111111111111111"}]},"mod":{"id":"racers","name":"Racers","repo":"somebody/racersmp","mods_dir":"{install}/mods"}})";
const std::string kManifest12 = R"({"format":1,"game":"kart","name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","min_launcher":"99.0.0","recomp":{"format":1,"name":"Kart","start":{"program":["kart"]}},"packages":{"windows-x64":[{"repo":"InfinityMP/kart","tag":"v1.0.0","name":"kart.zip","size":1,"sha256":"1111111111111111111111111111111111111111111111111111111111111111"}]},"mod":{"id":"racers","name":"Racers","repo":"somebody/racersmp","mods_dir":"{install}/mods"}})"; // for a later launcher
const std::string kManifest13 = R"({"format":1,"game":"taken","name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","recomp":{"format":1,"name":"Kart","start":{"program":["kart"]}},"packages":{"windows-x64":[{"repo":"InfinityMP/kart","tag":"v1.0.0","name":"kart.zip","size":1,"sha256":"1111111111111111111111111111111111111111111111111111111111111111"}]},"mod":{"id":"racers","name":"Racers","repo":"somebody/racersmp","mods_dir":"{install}/mods"}})"; // for a game that is another's
const std::string kEntry10 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.0.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.0.0","seal":"ll82OMVcMSxbnjgK6voC-Bq_h7TkynyM3SSraAexKeKDtdl96LThGIt4uWYmMkVZBBt5aA5jZ_UAb2041iLSAg","files":[{"system":"windows-x64","name":"racersmp-1.0.0-windows-x64.zip","size":1000,"sha256":"22956d3a992ea8fcc226810f7cf4cfbb0ddd96a9a770fb16da0177b68ef76fd6"},{"system":"linux-x64","name":"racersmp-1.0.0-linux-x64.zip","size":1000,"sha256":"c6bb06dfb166a451a91233faee99c05163540db47dd3c0052a7e3c0b001381aa"},{"system":"manifest","name":"infinity.json","size":415,"sha256":"76917e6ae0a39e6053bf6aa75f186db23bb6b8f1473e8af3fb2c82697f2b0e25"}]})";
const std::string kEntry11 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.1.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.1.0","seal":"hqraY8NGswq7czf80EQwyR6-2HEd0Lm9Og2eJtQFA82LDOjC-fuftMIZiyXe4gEvxLJ--ljqJAyZ4Yf3RC68AA","files":[{"system":"windows-x64","name":"racersmp-1.1.0-windows-x64.zip","size":1000,"sha256":"5664d064d0416eedf41eaf42435c30f2d54ac11ed23bf4e0daa49fcce1c68fdb"},{"system":"linux-x64","name":"racersmp-1.1.0-linux-x64.zip","size":1000,"sha256":"2cd29fe3c0b2122cf169243352c3fe5a843a7916bbed2dcc53c3a6390e2d8b50"},{"system":"manifest","name":"infinity.json","size":436,"sha256":"31cf9ce9c08b3effdf45510e82995be1f0038be0a4fd1e361f3dc4a4006e0ec9"}]})";
const std::string kEntry12 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.2.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.2.0","seal":"SN9FaJk3Th9V1PPNucIMh7PW3AaUASZb2Y-4_Nbtb3k2HHMtxeuQM9G4oANpiOd1PFcWdEvN7XZISQvSQ771DQ","files":[{"system":"windows-x64","name":"racersmp-1.2.0-windows-x64.zip","size":1000,"sha256":"51ddac611e93c2909b0e0adff7052d45b158da042a9a5ef035beaea3b50f311d"},{"system":"linux-x64","name":"racersmp-1.2.0-linux-x64.zip","size":1000,"sha256":"f4f0ef3862b11fb425a3fef10cc186d2ce8b6ad4eb40eaaf3e92228358e5baf9"},{"system":"manifest","name":"infinity.json","size":439,"sha256":"5ca8c9f23fa348face41f494ff87eaf7e0c0d6d2872602be7b38b046b4d48b7e"}]})";
const std::string kEntry13 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.3.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.3.0","seal":"RWYR0y4Kb-hJ4bTeLsk-AUa5Y6Aizb4ZvhLZvoMFgkm2Vb7tZNJ46XReToXIXK8lVQgQENuGzVbGbI1ZyimmDw","files":[{"system":"windows-x64","name":"racersmp-1.3.0-windows-x64.zip","size":1000,"sha256":"c48f17aa2cb2fb88e56880abf229eef46cc414f40f9e0f40af043dfb7f7b4744"},{"system":"linux-x64","name":"racersmp-1.3.0-linux-x64.zip","size":1000,"sha256":"4b1d2af3009d32cad3517c6aa1c1efdc59e44dd53f6382b40f71575608781293"},{"system":"manifest","name":"infinity.json","size":416,"sha256":"b6be9163cdbd4de4480d7a8c6cdd0001e883fc06b6e24ef8cdcdaf8fcbb304e2"}]})";
std::string List(const std::string &entries) { return R"({"format":1,"platform":"pc","builds":[)" + entries + "]}"; }

} // namespace

TEST_CASE("live library: each version's infinity.json is fetched once, checked and kept") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "live-kept", kept = root / "approved-mods.json";
    fs::remove_all(root);
    std::string entries = kEntry10;
    std::map<std::string, std::string> manifests;
    std::atomic<int> fetched{0};
    const auto list = [&]() -> std::optional<std::string> { return entries.empty() ? std::nullopt : std::optional(List(entries)); };
    const auto manifest = [&](const std::string &app, const std::string &sha256) -> std::optional<std::string> {
        ++fetched;
        CHECK(app == "racersmp");
        const auto it = manifests.find(sha256);
        return it == manifests.end() ? std::nullopt : std::optional(it->second);
    };
    const auto of = [&](const std::string &entry) { return ParseApprovedList(List(entry), {kKey})->builds.at(0).Manifest()->sha256; };
    {
        ApprovedMods mods(list, kept, {kKey}, manifest, "2.0.0");
        const auto ask = [&] {
            mods.Ask(true);
            mods.Wait(std::chrono::seconds(10));
            return mods.Snapshot();
        };
        CHECK_FALSE(mods.Snapshot().apps);
        // it does not come, then it is another file: the version is not there yet
        REQUIRE(ask().list);
        CHECK(mods.Snapshot().list->builds.empty());
        manifests[of(kEntry10)] = kManifest11;
        CHECK(ask().list->builds.empty());
        CHECK(mods.Snapshot().apps->empty());
        manifests[of(kEntry10)] = kManifest10;
        ApprovedSnapshot now = ask();
        CHECK(now.list->builds.size() == 1);
        REQUIRE(now.apps->size() == 1);
        CHECK((now.apps->front().listed && now.apps->front().manifest == kManifest10 && now.apps->front().build.authors == "Ann"));
        CHECK(fetched == 3);
        const auto same = now.apps;
        CHECK(ask().apps == same); // nothing changed: the very same
        CHECK(fetched == 3);

        entries = kEntry11, manifests[of(kEntry11)] = kManifest11;
        CHECK(ask().apps->front().build.version == "1.1.0");
        // the next one is for a later launcher: the app stays as it was, and nothing of the new one is installed
        entries = kEntry12, manifests[of(kEntry12)] = kManifest12;
        now = ask();
        CHECK(now.list->builds.empty());
        REQUIRE(now.apps->size() == 1);
        CHECK((now.apps->front().build.version == "1.1.0" && now.apps->front().listed));
        // nor does one that finds no place take the one that has
        PackSet folder;
        folder.Add({"sgdb-6", {kRecomp, R"({"id":"sgdb-6","name":"T","repo":"a/b"})"}, {}, {}});
        mods.UseLibrary(&folder);
        entries = Changed(kEntry13, "\"steamgriddb\":5", "\"steamgriddb\":6"), manifests[of(kEntry13)] = kManifest13;
        now = ask();
        CHECK(now.list->builds.empty());
        CHECK((now.apps->size() == 1 && now.apps->front().build.version == "1.1.0" && now.apps->front().listed));
        // off the list, or taken back: still described, for who has it
        entries = R"({"app":"racersmp","state":"paused","scope":"app","reason":""},{"app":"other","state":"paused","scope":"app","reason":""})";
        now = ask();
        REQUIRE(now.apps->size() == 1);
        CHECK((now.apps->at(0).build.app == "racersmp" && !now.apps->at(0).listed));
        entries = kEntry11;
        CHECK(ask().apps->front().listed);
    }
    entries.clear(), manifests.clear(), fetched = 0;
    {
        ApprovedMods offline(list, kept, {kKey}, manifest, "2.0.0"); // the next start: at once, before anybody is asked
        const ApprovedSnapshot now = offline.Snapshot();
        REQUIRE(now.apps);
        REQUIRE(now.apps->size() == 1);
        CHECK((now.apps->front().build.version == "1.1.0" && now.apps->front().listed && now.apps->front().manifest == kManifest11));
        CHECK(now.list->builds.empty());
    }
    // somebody wrote in what is kept: it is not taken
    const fs::path file = root / "approved" / "app-racersmp.json";
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    std::ofstream(file, std::ios::binary | std::ios::trunc) << Changed(text, "\\\"Racers\\\"", "\\\"Rakers\\\"");
    CHECK(ApprovedMods(list, kept, {kKey}, manifest, "2.0.0").Snapshot().apps->empty());
    CHECK(ApprovedMods(list, kept, {}, manifest, "2.0.0").Snapshot().apps->empty()); // nor under no key
    fs::remove_all(root);
}

namespace {

class Store final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override { return entries = list, true; }
    GameApps Apps() const override { return apps; }
    bool SaveApps(const GameApps &now) override { return apps = now, true; }
    AgreedApps Agreed() const override { return agreed; }
    bool SaveAgreed(const AgreedApps &now) override { return !full && (agreed = now, true); }
    fs::path Folder() const override { return root; }
    std::vector<LibraryEntry> entries;
    GameApps apps;
    AgreedApps agreed;
    bool full = false; // the disk
    fs::path root;
};

class NoProbe final : public system::ISystemProbe {
  public:
    system::SystemReport Scan() override { return {}; }
    std::unique_ptr<system::IRunner> MakeRunner(const system::RunnerInfo &) override { return nullptr; }
};

class Downloads final : public system::IDownloader {
  public:
    fs::path source;
    std::vector<std::string> hashes;
    bool fails = false;
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &, const std::atomic<bool> &) override {
        hashes.push_back(r.expected_sha256);
        if (fails) return {}; // no network
        fs::create_directories(r.destination.parent_path());
        fs::copy_file(source, r.destination, fs::copy_options::overwrite_existing);
        system::DownloadResult out;
        out.status = system::DownloadResult::Status::Done;
        return out;
    }
};

class Processes final : public system::IProcessLauncher {
  public:
    std::atomic<int> started{0};
    int code = 0;
    std::string says; // a line of its output
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler on_line, std::string *) override {
        class Ended final : public system::IProcess {
          public:
            explicit Ended(int code) : code_(code) {}
            int64_t Pid() const override { return 1; }
            std::optional<int> ExitCode() override { return code_; }
            std::optional<int> Wait(int) override { return code_; }
            void Stop(bool) override {}

          private:
            int code_;
        };
        ++started;
        if (!says.empty() && on_line) on_line(says);
        return std::make_unique<Ended>(code);
    }
};

class Says final : public IApprovedMods {
  public:
    void Ask(bool) override {}
    ApprovedSnapshot Snapshot() const override { return {update::AskPhase::Known, std::make_shared<const ApprovedList>(list), nullptr, nullptr, std::make_shared<const ExtrasByApp>(extras)}; }
    void Wait(std::chrono::milliseconds) const override {}
    ApprovedList list;
    ExtrasByApp extras;
};

void MakeZip(const fs::path &zip, const std::map<std::string, std::string> &entries) {
    fs::remove(zip);
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

#ifdef _WIN32
constexpr char kHere = 'a'; // this computer's file of each app
const char *kExe = ".exe";
#else
constexpr char kHere = 'b';
const char *kExe = "";
#endif

// The launcher as the player has it: the apps, their games. Compose is what a reload does.
struct Launcher {
    fs::path root;
    PackSet library;
    std::vector<DescribedApp> apps;
    FirstApps first = kFirst;
    Store store;
    NoProbe probe;
    Downloads downloads;
    Processes processes;
    Says list;
    std::unique_ptr<LiveLibrary> live;
    std::unique_ptr<BuiltInCatalog> catalog;
    std::unique_ptr<GameLibrary> games;
    std::unique_ptr<GameService> service;

    explicit Launcher(const char *name) : root(fs::temp_directory_path() / "infinity-tests" / name) {
        fs::remove_all(root);
        fs::create_directories(root);
        downloads.source = root / "download.zip";
    }
    void Compose() {
        list.list = {};
        for (const DescribedApp &a : apps)
            if (a.listed) list.list.builds.push_back(a.build);
        service.reset(), games.reset();
        live = std::make_unique<LiveLibrary>(MergeLive(library, apps, PlayedWith(store.apps, store.entries, first), first, store.entries));
        catalog = std::make_unique<BuiltInCatalog>(live->packs.Files());
        REQUIRE(catalog->Errors().empty());
        games = std::make_unique<GameLibrary>(*catalog, store, root / "no-rl");
        service = std::make_unique<GameService>(*games, probe, downloads, processes, root / "data");
        service->SetApproved(&list);
        service->SetMods(live->options);
    }
    fs::path Install(const std::string &game, const std::string &program, const std::string &manifest) {
        const fs::path install = root / game;
        fs::create_directories(install);
        for (const std::string &f : {program + kExe, std::string("built.bin"), std::string("setup.exe")}) std::ofstream(install / f) << "x";
        std::ofstream(install / "recomplauncher.json") << manifest;
        LibraryEntry e;
        e.game_id = game, e.install = install;
        store.entries.push_back(e);
        return install;
    }
    const LibraryGame &Now(const char *game) {
        service->Refresh();
        return *service->Find(game);
    }
    SetupSnapshot SetUp(const char *game, const fs::path &copy = {}) {
        const SetupSnapshot s = Try(game, copy);
        CHECK_MESSAGE(s.phase == SetupSnapshot::Phase::Done, s.error_code, " ", s.error);
        return s;
    }
    SetupSnapshot Try(const char *game, const fs::path &copy = {}) { // however it ends
        std::string error;
        REQUIRE_MESSAGE(service->StartSetup(game, copy, {}, false, &error), error);
        for (int i = 0; i < 500 && service->Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        service->Refresh();
        return service->Setup();
    }
};

} // namespace

namespace {

// As above: a whole recomp in a release of somebody else's (courtmp's own holds its infinity.json and its words alone).
const std::string kTextsKey = "W3pdHqlhtphrQsFTPSe27KK3P0nrrP1aw33u9QJvLg0";
const std::string kTexts1 = R"({"pt-BR":{"game.about":"Corridas","fps":"Quadros"},"de":{"fps":"Bilder"}})";
const std::string kTexts2 = R"({"pt-BR":{"game.about":"Corridas de novo"},"xx!":{"fps":"?"}})";
const std::string kCourt1 = R"({"format":1,"game":"court","name":"Court","about":"Racing","repo":"ann/court","version":"0.8.0","recomp":{"format":1,"name":"Court","start":{"program":["court"]}},"packages":{"windows-x64":[{"repo":"ann/court","tag":"v0.8.0","name":"court-windows-x64.zip","size":5,"sha256":"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"}],"linux-x64":[{"repo":"ann/court","tag":"v0.8.0","name":"court-linux-x64.zip","size":5,"sha256":"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"}]},"texts":{"name":"infinity-texts.json","size":73,"sha256":"8499f4a56d0a0521bb196d05081310e912150d3272d2e67959f03cad20373e4d"}})";
const std::string kCourt2 = R"({"format":1,"game":"court","name":"Court","about":"Racing","repo":"ann/court","version":"0.9.0","recomp":{"format":1,"name":"Court","start":{"program":["court"]}},"packages":{"windows-x64":[{"repo":"ann/court","tag":"v0.9.0","name":"court-windows-x64.zip","size":5,"sha256":"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"}],"linux-x64":[{"repo":"ann/court","tag":"v0.9.0","name":"court-linux-x64.zip","size":5,"sha256":"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"}]},"texts":{"name":"infinity-texts.json","size":61,"sha256":"d6645a4d74c4d0d94d29027ddfd8b9aea1e2c38f1d6d0ab45a95e228288b08c9"}})";
const std::string kCourtEntry1 = R"({"app":"courtmp","name":"Court Online","state":"ok","version":"1.0.0","repo":"somebody/courtmp","tag":"v1.0.0","seal":"Wrs2X30FlhHCnVQh_CekpN2n3IFOdHCf5jTP4ibCCum27Q5RGUcS_LPJeuuoNoJPHkHyVJNVbWGOlXlPCkoeDA","files":[{"system":"manifest","name":"infinity.json","size":633,"sha256":"580206915dd8df35129088f5041865773a60e6c63827468f8ade464571bc5680"}]})";
const std::string kCourtEntry2 = R"({"app":"courtmp","name":"Court Online","state":"ok","version":"1.1.0","repo":"somebody/courtmp","tag":"v1.1.0","seal":"mtVoOwvz5MCGze8uCQ9uTISyLU7AmTyceXQGpep_f9L3pg6Fdzii921J6XAwTukGfOO9d86Zd3rLt15QtFkEAQ","files":[{"system":"manifest","name":"infinity.json","size":633,"sha256":"d818164019a3d72f63e1e9b6b07fd61a01944edc82548c7a8c914e889fe26305"}]})";

} // namespace

TEST_CASE("live library: a game's words in other languages come from its app's release, checked and kept") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "live-texts", kept = root / "approved-mods.json";
    fs::remove_all(root);
    std::string entry = kCourtEntry1;
    std::optional<std::string> words;
    std::atomic<int> fetched{0};
    const auto list = [&]() { return entry.empty() ? std::nullopt : std::optional(List(entry)); };
    const auto manifest = [&](const std::string &, const std::string &) { return std::optional(entry == kCourtEntry1 ? kCourt1 : kCourt2); };
    const auto texts = [&](const ApprovedBuild &build, const ApprovedFile &file) {
        ++fetched;
        CHECK((build.app == "courtmp" && file.name == "infinity-texts.json"));
        return words;
    };
    const auto shown = [](const ApprovedMods &mods, const char *language, const char *key) {
        const ApprovedSnapshot now = mods.Snapshot();
        const PackSet none;
        const LiveLibrary live = MergeLive(none, *now.apps, {});
        const GameWords game(live, now.texts ? *now.texts : AppTextsByApp());
        i18n::GameTextShelf shelf(game.Files());
        shelf.Use(language, {});
        const auto catalog = shelf.For("app-courtmp");
        const std::string text = catalog ? std::string(catalog->Get(key)) : std::string();
        return text == key ? std::string() : text;
    };
    {
        ApprovedMods mods(list, kept, {kTextsKey}, manifest, "2.0.0", texts);
        const auto ask = [&](int calls) { // the words come after the answer
            mods.Ask(true);
            mods.Wait(std::chrono::seconds(10));
            for (int i = 0; i < 500 && fetched < calls; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        };
        const auto comes = [&](const char *language, const char *key, const char *words_now) { // they are kept on the disk first
            for (int i = 0; i < 1000 && shown(mods, language, key) != words_now; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return shown(mods, language, key) == words_now;
        };
        ask(1);
        REQUIRE(mods.Snapshot().apps->size() == 1); // the game is there without them
        CHECK(mods.Snapshot().list->builds.size() == 1);
        CHECK(shown(mods, "pt-BR", "fps").empty());
        words = kTexts2; // another file than the one the seal covers
        ask(2);
        CHECK(shown(mods, "pt-BR", "fps").empty());
        words = kTexts1;
        ask(3);
        CHECK(comes("pt-BR", "fps", "Quadros"));
        CHECK(shown(mods, "pt-BR", "game.about") == "Corridas");
        CHECK(shown(mods, "de", "fps") == "Bilder");
        const auto same = mods.Snapshot().texts;
        ask(3);
        CHECK((mods.Snapshot().texts == same && fetched == 3));
        // the next version's: those before stay until they are here
        entry = kCourtEntry2, words.reset();
        ask(4);
        CHECK(mods.Snapshot().apps->front().build.version == "1.1.0");
        CHECK(shown(mods, "pt-BR", "game.about") == "Corridas");
        words = kTexts2;
        ask(5);
        CHECK(comes("pt-BR", "game.about", "Corridas de novo"));
        CHECK(shown(mods, "de", "fps").empty());
    }
    entry.clear();
    {
        const ApprovedMods offline(list, kept, {kTextsKey}, manifest, "2.0.0", texts);
        CHECK(shown(offline, "pt-BR", "game.about") == "Corridas de novo");
    }
    std::ofstream(root / "approved" / "texts-courtmp.json", std::ios::binary | std::ios::trunc) << kTexts1;
    CHECK(ApprovedMods(list, kept, {kTextsKey}, manifest, "2.0.0", texts).Snapshot().texts->empty()); // not the ones of this version
    CHECK(fetched == 5);
    fs::remove_all(root);

    // one that is not there keeps nobody else's away; no answer at all does until the next time
    const auto two = [&] { return std::optional(List(kCourtEntry1 + "," + kEntry10)); };
    for (const bool answered : {true, false}) {
        CAPTURE(answered);
        std::atomic<int> asked{0};
        ApprovedMods mods(two, {}, {kTextsKey, kKey}, [&](const std::string &app, const std::string &) {
            ++asked;
            return app == "courtmp" ? (answered ? std::optional<std::string>("") : std::nullopt) : std::optional(kManifest10);
        }, "2.0.0");
        mods.Ask(true);
        mods.Wait(std::chrono::seconds(10));
        CHECK(asked == (answered ? 2 : 1));
        CHECK(mods.Snapshot().apps->size() == (answered ? 1 : 0));
        CHECK(mods.Snapshot().whole == answered);
    }

    std::string wrong;
    CHECK(ReadAppTexts(kTexts1, &wrong).languages.size() == 2);
    CHECK(wrong.empty());
    CHECK(ReadAppTexts(kTexts2, &wrong).languages.size() == 1);
    CHECK(wrong.find("xx!") != std::string::npos);
    CHECK(ReadAppTexts(R"({"de":{"a":"one\ntwo\\n","b = c":"x","d":5}})").languages.at("de") == "a = one\\ntwo\\\\n\n");
    CHECK(ReadAppTexts("[]").languages.empty());
}

TEST_CASE("live library: a whole recomp in somebody else's release is approved as the files it names") {
    const auto list = ParseApprovedList(List(kCourtEntry1), {kTextsKey});
    REQUIRE(list);
    REQUIRE(list->builds.size() == 1);
    CHECK_FALSE(list->builds.front().HasFiles());
    Launcher l("live-pinned");
    const auto version = [&](const char *number, const char *recomp, char hash) {
        DescribedApp a = App("courtmp", number, R"({"format":1,"name":"Court","repo":"ann/court","version":")" + std::string(recomp) + R"(","version_file":"VERSION","update_rebuilds":false,
          "recomp":{"format":1,"name":"Court","repo":"ann/court","start":{"program":["court.exe","court"]}},"packages":)" + Packages("ann/court", hash) + "}");
        a.build.files = {{"manifest", "infinity.json", a.manifest.size(), Hash('0')}}, a.build.pinned = {Hash(hash)};
        return a;
    };
    l.apps = {version("1.0.0", "0.8.0", 'c')};
    l.Compose();
    const InfinityProfile p = l.catalog->Find("sgdb-80")->infinity; // a copy: the catalog goes with each Compose
    CHECK((p.App() == "courtmp" && p.app == "courtmp" && p.version == "0.8.0" && p.repo == "ann/court" && !p.mod));
    SetupPlan plan = l.service->PlanFresh("sgdb-80");
    CHECK(plan.blocker == "");
    REQUIRE(plan.package);
    CHECK((plan.package->sha256 == Hash('c') && plan.package->repo == "ann/court"));
    l.Install("sgdb-80", "court", R"({"format":1,"name":"Court","repo":"ann/court","start":{"program":["court.exe","court"]}})");
    MakeZip(l.downloads.source, {{"VERSION", "0.8.0"}, {std::string("court") + kExe, "y"}, {"recomplauncher.json", R"({"format":1,"name":"Court","repo":"ann/court","start":{"program":["court.exe","court"]}})"}});
    l.Compose();
    l.service->ChooseRelease("sgdb-80", p.PackageFor(Platform::WindowsX64)->assets.front(), ChosenBy::Player);
    l.SetUp("sgdb-80");
    CHECK(l.Now("sgdb-80").ReadyToPlay());
    // its app's next version names a newer recomp: that is what comes, by itself
    l.apps = {version("1.1.0", "0.9.0", 'd')};
    l.Compose();
    REQUIRE(l.service->Plan("sgdb-80").package);
    CHECK(l.service->Plan("sgdb-80").package->sha256 == Hash('d'));
    // one taken back is known by the files it named
    TakenBack taken;
    taken.app = "courtmp", taken.sha256 = {l.Now("sgdb-80").entry.package_sha256};
    l.list.list.taken_back = {taken};
    std::string error;
    CHECK_FALSE(l.service->Play("sgdb-80", {}, &error));
    CHECK(error == "taken-back");
}

TEST_CASE("live library: an app goes from its recomp's repository to a fork of it and back, in the player's one install") {
    // the app's version names somebody's recomp, then a fork of it with a change of the app's own, then theirs again once it has that change
    const std::string upstream = "ann/court", fork = "bob/court";
    const auto version = [&](const char *number, const std::string &repo, const std::string &recomp, char hash, const std::string &repos) {
        const auto asset = [&](const char *system) { return R"([{"repo":")" + repo + R"(","tag":"v)" + recomp + R"(","name":"court-)" + recomp + "-" + system + R"(.zip","size":1,"avx2":false,"sha256":")" + Hash(hash) + R"("}])"; };
        DescribedApp a = App("courtmp", number, R"({"format":1,"name":"Court","repo":")" + repo + R"(","version":")" + recomp + R"(","update_rebuilds":true,"proof":["portable.txt"],)" + repos +
                                                    R"(,"data_places":["{install}/portable/data"],"recomp":{"format":1,"name":"Court","repo":")" + repo + R"(","start":{"program":["court.exe","court"]},
          "prepare":{"program":["setup.exe"],"args":[],"done":["{data}/built.bin"],"keeps_copy":true},
          "saves":["{data}/user/save","{data}/mii-profile.json"],"config":[{"id":"main","format":"ini","file":[{"path":"{data}/user/court.ini"}]}]},"packages":{"windows-x64":)" + asset("win") + R"(,"linux-x64":)" + asset("linux") + "}}");
        a.build.files = {{"manifest", "infinity.json", a.manifest.size(), Hash('0')}}, a.build.pinned = {Hash(hash)};
        return a;
    };
    const DescribedApp theirs = version("1.0.0", upstream, "0.9.2", 'c', R"("channel":"official")");
    const DescribedApp ours = version("1.1.0", fork, "0.9.3-infinity.1", 'd', R"("channel":"fork","known_repos":["ann/court"])");
    const DescribedApp again = version("1.2.0", upstream, "0.9.3", 'e', R"("channel":"official","accepted_repos":["bob/court"])");
    const auto file = [&](const std::string &repo) { return R"({"format":1,"name":"Court","repo":")" + repo + R"(","start":{"program":["court.exe","court"]},"prepare":{"program":["setup.exe"],"args":[],"done":["{data}/built.bin"],"keeps_copy":true}})"; };
    const std::map<std::string, std::string> player = {{"user/save/cup.dat", "gold"}, {"mii-profile.json", "a face"}, {"user/court.ini", "vsync=0"}, {"built.bin", "x"}};

    // the versions: the fork's is after the one it is made from, before the one of its number, and a finished one
    CHECK((update::CompareVersions("0.9.3-infinity.1", "0.9.2") > 0 && update::CompareVersions("0.9.3-infinity.1", "0.9.3") < 0));
    CHECK((update::CompareVersions("0.9.3-infinity.10", "0.9.3-infinity.2") > 0 && update::CompareVersions("0.9.4-infinity.1", "0.9.3") > 0));
    CHECK(update::StageOf("v0.9.3-infinity.1") == update::Stage::Final);

    Launcher l("live-fork");
    const char *id = "sgdb-80";
    const auto install = [&](bool by_launcher) {
        fs::remove_all(l.root / id);
        l.store.entries.clear();
        const fs::path folder = l.Install(id, "court", file(upstream));
        std::ofstream(folder / "portable.txt") << "";
        for (const auto &[name, text] : player) {
            fs::create_directories((folder / "portable/data" / name).parent_path());
            std::ofstream(folder / "portable/data" / name, std::ios::binary) << text;
        }
        if (by_launcher) l.store.entries.front().package = "court-0.9.2-win.zip", l.store.entries.front().package_sha256 = Hash('c'), l.store.entries.front().package_version = "0.9.2", l.store.entries.front().built = Hash('c');
        return folder;
    };
    // carries: whose recomplauncher.json the package has in it ("" none)
    const auto take = [&](const DescribedApp &app, const std::string &carries, const char *program) {
        std::map<std::string, std::string> files = {{std::string("court") + kExe, program}, {"portable.txt", ""}, {"portable/data/user/court.ini", "vsync=1"}};
        if (!carries.empty()) files["recomplauncher.json"] = file(carries);
        MakeZip(l.downloads.source, files);
        l.apps = {app};
        l.Compose();
        REQUIRE(l.service->Plan(id).package);
        CHECK(l.service->Plan(id).blocker.empty());
        CHECK_FALSE(l.service->Plan(id).needs_copy); // the player is not asked for the game's files again
        l.SetUp(id);
    };
    const auto intact = [&](const fs::path &folder, const char *program) {
        for (const auto &[name, text] : player) CHECK_MESSAGE(Read(folder / "portable/data" / name) == text, name);
        CHECK(Read(folder / (std::string("court") + kExe)) == program);
        CHECK((l.store.entries.size() == 1 && l.store.entries.front().install == folder && l.live->options.at(id).size() == 1)); // no second copy
        CHECK(l.Now(id).ReadyToPlay());
        CHECK(l.service->Plan(id).Empty());
    };
    for (const std::string &carried : {upstream, std::string()}) { // the fork's package may still name the recomp it is made from, or have no such file
        const fs::path folder = install(true);
        l.apps = {theirs};
        l.Compose();
        CHECK((l.Now(id).ReadyToPlay() && l.service->Plan(id).Empty()));
        l.apps = {ours};
        l.Compose();
        CHECK((l.service->Plan(id).update && l.service->Plan(id).package->sha256 == Hash('d'))); // the page's "update" mark
        CHECK_FALSE(l.Now(id).ReadyToPlay());                                                    // and the game waits for it
        take(ours, carried, "ours");
        intact(folder, "ours");
        CHECK(RecompRepo(l.Now(id).facts.game->infinity) == fork);
        l.apps = {again};
        l.Compose();
        CHECK((l.service->Plan(id).update && l.service->Plan(id).package->sha256 == Hash('e')));
        CHECK(l.Now(id).ReadyToPlay()); // the fork plays until then
        take(again, carried, "theirs");
        intact(folder, "theirs");
    }
    { // a folder of the player's own: the fork goes into it, and from then on the launcher keeps it
        const fs::path folder = install(false);
        l.apps = {theirs};
        l.Compose();
        CHECK((l.Now(id).ReadyToPlay() && l.service->Plan(id).Empty()));
        take(ours, upstream, "ours");
        intact(folder, "ours");
        take(again, upstream, "theirs");
        intact(folder, "theirs");
    }
    { // a new player
        l.store.entries.clear();
        l.apps = {ours};
        l.Compose();
        const SetupPlan plan = l.service->PlanFresh(id);
        REQUIRE(plan.package);
        CHECK((plan.blocker.empty() && plan.package->repo == fork && plan.package->tag == "v0.9.3-infinity.1"));
    }
    fs::remove_all(l.root);
}

TEST_CASE("live library: after an update a game plays once its setup went through, whatever its app says of its updates") {
    const auto manifest = std::string(R"({"format":1,"name":"Court","repo":"ann/court","start":{"program":["court.exe","court"]},"prepare":{"program":["setup.exe"],"args":[],"done":["{install}/built.bin"],"keeps_copy":true}})");
    const auto version = [&](const char *number, const std::string &recomp, char hash) {
        DescribedApp a = App("courtmp", number, R"({"format":1,"name":"Court","repo":"ann/court","version":")" + recomp + R"(","update_rebuilds":false,"recomp":)" + manifest + R"(,"packages":)" + Packages("ann/court", hash) + "}");
        a.build.files = {{"manifest", "infinity.json", a.manifest.size(), Hash('0')}}, a.build.pinned = {Hash(hash)};
        return a;
    };
    const char *id = "sgdb-80";
    using Phase = SetupSnapshot::Phase;
    Launcher l("live-update-setup");
    const fs::path folder = l.Install(id, "court", manifest);
    LibraryEntry &entry = l.store.entries.front();
    entry.package = "a.zip", entry.package_sha256 = Hash('c'), entry.package_version = "0.8.0", entry.built = Hash('c');
    l.apps = {version("1.0.0", "0.8.0", 'c')};
    l.Compose();
    CHECK((l.Now(id).ReadyToPlay() && l.service->Plan(id).Empty()));

    MakeZip(l.downloads.source, {{std::string("court") + kExe, "new"}, {"setup.exe", "new"}, {"recomplauncher.json", manifest}});
    l.apps = {version("1.1.0", "0.9.0", 'd')};
    l.Compose();
    SetupPlan plan = l.service->Plan(id);
    REQUIRE(plan.package);
    CHECK((plan.update && plan.build && plan.check && !plan.needs_copy));

    // it did not come: the version the player has is still the one there, and still plays
    l.downloads.fails = true;
    CHECK(l.Try(id).phase == Phase::Failed);
    CHECK((l.Now(id).entry.package_sha256 == Hash('c') && !l.Now(id).entry.rebuild && !l.Now(id).SetupDue()));
    CHECK(l.processes.started == 0);

    // unpacked, and its setup fails: what the old version built is there, and does not play; nor after a restart
    l.downloads.fails = false, l.processes.code = 1, l.processes.says = "progress 0.5 Building";
    l.Compose();
    CHECK(l.Try(id).phase == Phase::Failed);
    CHECK((l.processes.started == 1 && Read(folder / (std::string("court") + kExe)) == "new" && l.Now(id).facts.set_up));
    CHECK((l.Now(id).entry.package_sha256 == Hash('d') && !l.Now(id).ReadyToPlay()));
    plan = l.service->Plan(id);
    CHECK((plan.build && !plan.package && plan.needs_copy)); // the files kept may be why: the player's are asked for
    l.Compose();
    CHECK_FALSE(l.Now(id).ReadyToPlay());
    plan = l.service->Plan(id);
    CHECK((plan.build && !plan.package && !plan.needs_copy));

    l.processes.code = 0;
    l.SetUp(id);
    CHECK((l.processes.started == 2 && l.Now(id).ReadyToPlay() && l.service->Plan(id).Empty()));
    l.Compose();
    CHECK(l.Now(id).ReadyToPlay());

    // updated by a launcher from before, without its setup: that runs once
    l.store.entries.front().built.clear();
    l.Compose();
    CHECK_FALSE(l.Now(id).ReadyToPlay());
    CHECK((l.service->Plan(id).build && l.service->Plan(id).check && !l.service->Plan(id).package && !l.service->Plan(id).needs_copy));
    // one that cannot even begin without the player's files does not keep them from the game
    l.processes.code = 2, l.processes.says = "error: the following required arguments were not provided";
    l.SetUp(id);
    CHECK(l.Now(id).ReadyToPlay());
    l.service.reset();
    fs::remove_all(l.root);
}

TEST_CASE("live library: under a mod, the recomp its app names moves on where it is the network's own") {
    Launcher l("live-moves");
    const auto version = [&](const std::string &repo, const char *recomp, char hash) {
        return App("kartmp", "2.0.0", R"({"format":1,"name":"Kart","repo":")" + repo + R"(","version":")" + recomp + R"(","version_file":"VERSION","recomp":)" +
                                          Changed(kRecomp, "InfinityMP/kart", repo) + R"(,"packages":)" + Packages(repo, hash) + R"(,"mod":{"id":"kartmp","name":"KartMP","mods_dir":"{install}/mods"}})");
    };
    const fs::path install = l.Install("kart", "kart", kRecomp), mod = install / "mods" / "kartmp";
    fs::create_directories(mod);
    std::ofstream(mod / "mod.json") << R"({"version":"2.0.0"})";
    std::ofstream(install / "VERSION") << "1.0.0";
    l.apps = {version("InfinityMP/kart", "1.0.0", '1')};
    l.Compose();
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty());
    l.apps = {version("InfinityMP/kart", "1.1.0", '9')};
    l.Compose();
    REQUIRE(l.service->Plan("kart").package);
    CHECK(l.service->Plan("kart").package->sha256 == Hash('9'));
    // the player's own choice stays
    l.store.entries.front().held = true;
    l.Compose();
    CHECK(l.service->Plan("kart").Empty());
    l.store.entries.front().held = false;
    // another author's: when the player says so
    std::ofstream(install / "recomplauncher.json") << Changed(kRecomp, "InfinityMP/kart", "ann/kart");
    l.apps = {version("ann/kart", "1.1.0", '9')};
    l.Compose();
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty());
    // the mod's own author's: with the mod, whose release says so
    l.apps.front().build.repo = "Ann/kartmp";
    l.Compose();
    REQUIRE(l.service->Plan("kart").package);
    CHECK(l.service->Plan("kart").package->sha256 == Hash('9'));
    // but not over an install of somebody else's build
    std::ofstream(install / "recomplauncher.json") << Changed(kRecomp, "InfinityMP/kart", "bob/kart");
    l.Compose();
    CHECK(l.service->Plan("kart").package == nullptr);
}

TEST_CASE("live library: a game without a build for this system is not installed anew, and one that is there stays") {
    const std::string only = Changed(kKart, Packages("InfinityMP/kart", '1'), R"({"windows-x64":[)" + AssetJson("InfinityMP/kart", "game-1.0.0-win.zip", '1') + "]}");
    DescribedApp mod = App("kartmp", "2.0.0", kKart); // the recomp has both, its mod's file is for Windows alone
    mod.build.files.pop_back();
    CHECK((Merge({App("kartmp", "2.0.0", kKart)}).options.at("kart")[0].BuiltFor(Platform::LinuxX64) && Merge({App("smashmp", "1.0.0", kSmash)}).options.at("sgdb-79")[0].BuiltFor(Platform::LinuxX64)));
    for (const DescribedApp &app : {App("kartmp", "2.0.0", only), mod}) {
        const LiveLibrary live = Merge({app});
        CHECK((live.options.at("kart")[0].BuiltFor(Platform::WindowsX64) && !live.options.at("kart")[0].BuiltFor(Platform::LinuxX64)));
        Launcher l("live-system");
        const bool windows = CurrentHost(system::SystemReport{}).platform == Platform::WindowsX64;
        l.apps = {app};
        l.Compose();
        CHECK(l.service->BuiltHere("kart") == windows);
        CHECK((l.service->PlanFresh("kart").blocker == "no-linux") == !windows);
        // another app of the game that has one: the game can be added, with that one
        l.apps = {app, App("racersmp", "1.2.0", kRacers)};
        l.Compose();
        CHECK(l.service->BuiltHere("kart"));
        // there already, whatever it runs through
        l.apps = {app};
        l.Install("kart", "kart", kRecomp);
        l.Compose();
        CHECK(l.service->Plan("kart").blocker != "no-linux");
        // and one the launcher had installed, whose files are gone, comes back
        l.store.entries.front().install = l.root / "gone", l.store.entries.front().package = "game-1.0.0-win.zip";
        l.Compose();
        CHECK(l.service->Plan("kart").blocker != "no-linux");
        l.store.entries.front().package.clear();
        l.Compose();
        CHECK((l.service->Plan("kart").blocker == "no-linux") == !windows);
        // nor is a folder of the player's own that is away for now
        l.store.entries.front().origin = LibraryEntry::Origin::Folder;
        l.Compose();
        CHECK(l.service->Plan("kart").blocker != "no-linux");
        fs::remove_all(l.root);
    }
}

TEST_CASE("live library: on Windows no game is held back for its system") {
    Launcher l("live-linux-only");
    l.apps = {App("kartmp", "2.0.0", Changed(kKart, Packages("InfinityMP/kart", '1'), R"({"linux-x64":[)" + AssetJson("InfinityMP/kart", "game-1.0.0-linux.zip", '1') + "]}"))};
    l.Compose();
    CHECK(l.service->BuiltHere("kart"));
    CHECK(l.service->PlanFresh("kart").blocker != "no-linux");
    fs::remove_all(l.root);
}

TEST_CASE("live library: what the player chose is in library.json") {
    LibraryEntry e;
    e.game_id = "kart", e.install = "kart", e.mod_sha256 = Hash('7'), e.mod_version = "1.0", e.rebuild = true;
    CHECK(e.Taken("any").version == "1.0"); // from before a game had several
    e.Take("a", {Hash('8'), "2.0"});
    e.Take("b", {Hash('9'), "3.0"});
    CHECK((e.Taken("a").version == "2.0" && e.Taken("b").version == "3.0" && e.Taken("c").version.empty()));
    LibraryEntry gone = e;
    gone.game_id = "smash", gone.gone = true, gone.rebuild = false;
    const std::string text = WriteLibraryJson({e, gone}, {}, {{"kart", "b"}});
    CHECK(ReadLibraryApps(text) == GameApps{{"kart", "b"}});
    const auto back = ReadLibraryJson(text);
    REQUIRE(back.size() == 2);
    for (const LibraryEntry &b : back) CHECK((b.Taken("a").sha256 == Hash('8') && b.Taken("b").version == "3.0"));
    CHECK((back[0].rebuild && !back[1].rebuild));

    const fs::path file = fs::temp_directory_path() / "infinity-tests" / "live-library.json";
    fs::create_directories(file.parent_path());
    fs::remove(file);
    JsonLibraryStore store(file);
    CHECK(store.Save({e}));
    CHECK(store.SaveApps({{"kart", "a"}}));
    CHECK(store.SaveFolder("elsewhere"));
    CHECK(JsonLibraryStore(file).Apps() == GameApps{{"kart", "a"}});
    CHECK(store.SaveAgreed({{"racersmp", "Ann"}}));
    CHECK((store.SaveApps({{"kart", "b"}}) && store.SaveFolder("elsewhere")));
    e.declined = {Hash('1'), Hash('2')};
    CHECK(JsonLibraryStore(file).Save({e}));
    CHECK(JsonLibraryStore(file).Load().at(0).declined == e.declined);
    CHECK((JsonLibraryStore(file).Agreed() == AgreedApps{{"racersmp", "Ann"}} && JsonLibraryStore(file).Folder() == "elsewhere"));
    CHECK(JsonLibraryStore(file).Load().size() == 1);
    fs::remove(file);
}

TEST_CASE("live library: a game goes from one online mod to another and back, each with its own settings") {
    Launcher l("live-choose");
    l.apps = {App("kartmp", "2.0.0", kKart), App("racersmp", "1.2.0", kRacers)};
    const fs::path install = l.Install("kart", "kart", kRecomp), own = install / "mods" / "kartmp", other = install / "mods" / "racers";
    fs::create_directories(own);
    std::ofstream(own / "mod.json") << R"({"version":"2.0.0","keep":["mine.ini"]})";
    std::ofstream(own / "mine.ini") << "own settings";
    l.Compose();
    REQUIRE(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty());
    CHECK(l.store.apps.at("kart") == "kartmp"); // from before the games came as apps: it goes on as that one's
    REQUIRE(l.service->ModsOf("kart").size() == 2);
    CHECK(l.service->ModsOf("smash").empty());

    std::string error;
    CHECK_FALSE(l.service->UseApp("kart", "nobody", &error));
    REQUIRE_MESSAGE(l.service->UseApp("kart", "racersmp", &error), error);
    CHECK_FALSE(fs::exists(own));
    CHECK(l.store.apps.at("kart") == "racersmp");
    l.service->Refresh(); // still as it was described: nothing learnt from that
    CHECK(l.store.apps.at("kart") == "racersmp");
    l.Compose();
    CHECK_FALSE(l.Now("kart").ReadyToPlay()); // the old one was in the game's code
    SetupPlan plan = l.service->Plan("kart");
    CHECK((plan.install_mod && plan.build && plan.needs_copy));
    CHECK(plan.mod->sha256 == Hash(kHere));
    MakeZip(l.downloads.source, {{"racers/mod.json", R"({"version":"5","keep":["set.ini"]})"}, {"racers/set.ini", "default"}});
    std::ofstream(l.root / "copy.iso") << "x";
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty());
    CHECK((l.Now("kart").entry.mod_app == "racersmp" && l.Now("kart").facts.mod_version == "1.2.0"));
    std::ofstream(other / "set.ini") << "other settings";

    // back to the first: its copy comes back with its settings, brought up to date
    REQUIRE(l.service->UseApp("kart", "kartmp", &error));
    l.Compose();
    CHECK(l.service->ModsOf("kart")[0].in_use);
    CHECK_FALSE(l.service->Extras("kart")); // not known
    l.list.extras = {{"racersmp", AppExtras{"racersmp", true, {}, {}}}};
    CHECK_FALSE(l.service->Extras("kart")); // the other one's, not the one it is played with
    l.list.extras = {{"kartmp", AppExtras{"kartmp", true, {}, {}}}};
    CHECK(l.service->Extras("kart"));
    CHECK_FALSE(l.service->Extras("nothing"));
    REQUIRE(l.service->Plan("kart").install_mod);
    MakeZip(l.downloads.source, {{"kartmp/mod.json", R"({"version":"2.0.0","keep":["mine.ini"]})"}, {"kartmp/mine.ini", "default"}});
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(Read(own / "mine.ini") == "own settings");
    CHECK_FALSE(fs::exists(other));
    CHECK(l.service->Plan("kart").Empty());

    // and to the other again
    REQUIRE(l.service->UseApp("kart", "racersmp", &error));
    l.Compose();
    MakeZip(l.downloads.source, {{"racers/mod.json", R"({"version":"5","keep":["set.ini"]})"}, {"racers/set.ini", "default"}});
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(Read(other / "set.ini") == "other settings");
    // it is no longer offered: who has it keeps it, and nothing newer is taken
    l.apps[1].listed = false;
    l.Compose();
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.Now("kart").facts.game->infinity.mod->app == "racersmp");
    CHECK(l.service->Plan("kart").Empty());
    // taken off Home, the game starts anew
    l.service->Remove("kart");
    CHECK(l.store.apps.empty());
}

TEST_CASE("live library: nothing of a community mod is installed before the player agrees, once for each developer") {
    Launcher l("live-community");
    l.apps = {App("kartmp", "2.0.0", kKart), App("racersmp", "1.2.0", kRacers)};
    const auto community = [&](const char *developer) { l.apps[1].build.trusted = false, l.apps[1].build.developer = developer; };
    community("Eve");
    const fs::path install = l.Install("kart", "kart", kRecomp), own = install / "mods" / "kartmp";
    fs::create_directories(own);
    std::ofstream(own / "mod.json") << R"({"version":"2.0.0"})";
    std::ofstream(l.root / "copy.iso") << "x";
    MakeZip(l.downloads.source, {{"racers/mod.json", R"({"version":"5"})"}});
    l.Compose();
    REQUIRE(l.Now("kart").ReadyToPlay());
    CHECK((l.service->ModsOf("kart")[0].trusted && !l.service->ModsOf("kart")[1].trusted && l.service->ModsOf("kart")[1].developer == "Eve"));
    CHECK((l.service->ModsOf("kart")[1].author == "somebody")); // not what Eve says of the authors
    CHECK_FALSE(l.service->AskCommunity("kart", "kartmp"));

    // in the place of another: nothing is touched before the yes
    std::string error;
    CHECK_FALSE(l.service->UseApp("kart", "racersmp", &error));
    CHECK((error == "community" && fs::exists(own / "mod.json") && l.store.apps.at("kart") == "kartmp"));
    const auto asked = l.service->AskCommunity("kart", "racersmp");
    REQUIRE(asked);
    CHECK((asked->app == "racersmp" && asked->name == "Racers" && asked->developer == "Eve"));
    l.store.full = true;
    CHECK_FALSE(l.service->AgreeToCommunity(*asked));
    CHECK_FALSE(l.service->UseApp("kart", "racersmp", &error));
    l.store.full = false;
    REQUIRE(l.service->AgreeToCommunity(*asked));
    CHECK(l.store.agreed == AgreedApps{{"racersmp", "Eve"}});
    REQUIRE_MESSAGE(l.service->UseApp("kart", "racersmp", &error), error);
    l.Compose();
    CHECK_FALSE(l.service->AskCommunity("kart")); // its setup asks no more, nor does the next version
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(l.Now("kart").ReadyToPlay());
    l.apps[1] = App("racersmp", "1.3.0", kRacers);
    community("Eve");
    l.Compose();
    REQUIRE(l.service->Plan("kart").mod);
    CHECK_FALSE(l.service->AskCommunity("kart"));

    // another developer has it now: asked about again, and no leaves the game as it is
    community("Mallory");
    l.apps[1].build.files[0].sha256 = Hash('c'), l.apps[1].build.files[1].sha256 = Hash('d');
    l.Compose();
    const size_t downloads = l.downloads.hashes.size();
    REQUIRE(l.service->Plan("kart").mod);
    REQUIRE(l.service->AskCommunity("kart"));
    CHECK(l.service->AskCommunity("kart")->developer == "Mallory");
    CHECK_FALSE(l.service->StartSetup("kart", l.root / "copy.iso", {}, false, &error));
    CHECK(error == "community");
    CHECK(l.downloads.hashes.size() == downloads);
    l.service->DeclineCommunity("kart");
    CHECK((l.service->Plan("kart").Empty() && l.Now("kart").ReadyToPlay() && !l.service->AskCommunity("kart")));
    CHECK(l.Now("kart").facts.mod_version == "1.2.0");
    // the player asks for it all the same, on the game's page: the question again
    l.service->ChooseModRelease("kart", *l.service->Approval("kart").asset, ChosenBy::Player);
    CHECK((l.service->Plan("kart").mod && l.service->AskCommunity("kart")));
    l.service->DeclineCommunity("kart");
    CHECK(l.service->Plan("kart").Empty());
    // the no holds at the next start too, for that file: another one is asked about
    l.Compose();
    CHECK((l.service->Plan("kart").Empty() && l.Now("kart").ReadyToPlay()));
    const DescribedApp declined = l.apps[1];
    l.apps[1] = App("racersmp", "1.4.0", kRacers);
    community("Mallory");
    l.apps[1].build.files[0].sha256 = Hash('e'), l.apps[1].build.files[1].sha256 = Hash('f');
    l.Compose();
    CHECK(l.service->AskCommunity("kart"));
    // setting it up again from new files is of that app too, though nothing comes
    l.apps[1] = declined;
    l.Compose();
    l.service->RequestRebuild("kart");
    CHECK((l.service->Plan("kart").build && !l.service->Plan("kart").mod && l.service->AskCommunity("kart")));
    l.service->ForgetRelease("kart");
    // a developer Infinity knows needs no yes, and neither does one agreed to: it comes by itself again
    l.apps[1].build.trusted = true;
    l.Compose();
    CHECK((l.service->Plan("kart").mod && !l.service->AskCommunity("kart")));
    l.apps[1] = declined;
    l.Compose();
    CHECK(l.service->Plan("kart").Empty());
    REQUIRE(l.service->AgreeToCommunity({"racersmp", "Racers", "Mallory"}));
    CHECK(l.service->Plan("kart").mod);
}

TEST_CASE("live library: no to a community recomp's update leaves the one that is there") {
    Launcher l("live-community-update");
    const std::string whole = R"({"format":1,"name":"Smash","version_file":"VERSION","recomp":{"format":1,"name":"Smash","repo":"somebody/smashmp","start":{"program":["smash.exe","smash"]}}})";
    const auto version = [&](const char *v, char hash, bool trusted) {
        DescribedApp a = App("smashmp", v, whole);
        a.build.files = {{"windows-x64", "smash-win.zip", 10, Hash(hash)}, {"linux-x64", "smash-linux.zip", 11, Hash(hash)}};
        a.build.trusted = trusted, a.build.developer = "Eve";
        l.apps = {a};
        l.Compose();
    };
    version("1.0.0", '6', true); // known when it was installed, and not since
    std::string error;
    LibraryEntry e;
    e.game_id = "sgdb-79", e.install = l.root / "smash";
    l.store.entries.push_back(e);
    l.Compose();
    MakeZip(l.downloads.source, {{std::string("smash") + kExe, "x"}, {"VERSION", "1.0.0"}});
    REQUIRE(l.SetUp("sgdb-79").phase == SetupSnapshot::Phase::Done);
    version("1.1.0", '7', false);
    REQUIRE(l.service->Plan("sgdb-79").package);
    REQUIRE(l.service->AskCommunity("sgdb-79"));
    l.service->DeclineCommunity("sgdb-79");
    CHECK((l.service->Plan("sgdb-79").Empty() && l.Now("sgdb-79").ReadyToPlay()));
    l.Compose();
    CHECK(l.service->Plan("sgdb-79").Empty());
    version("1.2.0", '8', false);
    CHECK(l.service->AskCommunity("sgdb-79"));
}

TEST_CASE("live library: a community recomp is asked about before it is installed, and what the list says now counts") {
    Launcher l("live-community-recomp");
    GameLibrary::UseLibraryRoot(l.root / "library");
    l.store.root = l.root / "library";
    l.apps = {App("racingmp", "1.0.0", kRacing)};
    l.apps[0].build.trusted = false, l.apps[0].build.developer = "";
    l.Compose();
    std::string error;
    REQUIRE(l.service->AddNew("sgdb-78", {}, &error)); // on Home: nothing comes of that alone
    const auto asked = l.service->AskCommunity("sgdb-78");
    REQUIRE(asked);
    CHECK((asked->app == "racingmp" && asked->developer == "somebody"));
    CHECK_FALSE(l.service->StartSetup("sgdb-78", {}, {}, false, &error));
    CHECK((error == "community" && l.downloads.hashes.empty()));
    l.service->DeclineCommunity("sgdb-78");
    CHECK(l.service->AskCommunity("sgdb-78")); // there is nothing to play without it
    l.list.list.builds[0].trusted = true; // a list that came since the games were put together
    CHECK_FALSE(l.service->AskCommunity("sgdb-78"));
    l.list.list.builds.clear(); // and without one, as the game is described
    CHECK(l.service->AskCommunity("sgdb-78", "racingmp"));
    GameLibrary::UseLibraryRoot({});
}

TEST_CASE("live library: a game goes from one recomp to another and back, each in a folder of its own") {
    Launcher l("live-recomps");
    GameLibrary::UseLibraryRoot(l.root / "library");
    l.store.root = l.root / "library";
    const std::string other = Changed(Changed(Changed(kRacers, "\"repo\":\"InfinityMP/kart\",\"version\"", "\"repo\":\"ann/kart\",\"version\""), Packages("InfinityMP/kart", '1'), Packages("ann/kart", '2')), kRecomp, Changed(kRecomp, "InfinityMP/kart", "ann/kart"));
    const std::string third = Changed(Changed(other, "\"id\":\"racers\"", "\"id\":\"rally\""), "\"name\":\"Racers\"", "\"name\":\"Rally\"");
    l.apps = {App("kartmp", "2.0.0", kKart), App("racersmp", "1.2.0", other), App("rallymp", "1.0.0", third)};
    const fs::path first = l.Install("kart", "kart", kRecomp);
    fs::create_directories(first / "mods" / "kartmp");
    std::ofstream(first / "mods" / "kartmp" / "mod.json") << R"({"version":"2.0.0"})";
    l.store.entries.front().copy = l.root / "copy.iso", l.store.entries.front().runner = "mine";
    l.Compose();
    REQUIRE(l.Now("kart").ReadyToPlay());
    CHECK_FALSE(l.service->Switched("kart"));

    std::string error;
    REQUIRE_MESSAGE(l.service->UseApp("kart", "racersmp", &error), error);
    CHECK(l.service->Switched("kart"));
    CHECK(l.service->Find("kart") == nullptr); // its folder is not what the game is described as, until that is anew
    CHECK_FALSE(l.service->AddNew("kart", {}, &error)); // nor does anything come over it meanwhile
    CHECK(error == "setting-up");
    CHECK_FALSE(l.service->UseApp("kart", "rallymp", &error));
    CHECK(l.store.apps.at("kart") == "racersmp");
    CHECK(fs::exists(first / "mods" / "kartmp" / "mod.json")); // as it is
    l.Compose();
    REQUIRE(l.service->Find("kart"));
    CHECK((l.Now("kart").entry.install == l.root / "library" / "racersmp" && !l.Now("kart").facts.installed && l.Now("kart").entry.copy.empty()));
    CHECK(l.service->Plan("kart").package->sha256 == Hash('2'));
    // library.json has it apart, for a launcher that does not know it
    const auto back = ReadLibraryJson(WriteLibraryJson(l.store.entries));
    REQUIRE(back.size() == 2);
    CHECK((back[0].aside.empty() && back[1].aside == "kartmp" && back[1].recomp == "infinitymp/kart" && back[1].install == first && back[1].runner == "mine"));

    // looked at only: going back leaves nothing of it
    REQUIRE(l.service->UseApp("kart", "kartmp", &error));
    l.Compose();
    CHECK((l.Now("kart").ReadyToPlay() && l.Now("kart").entry.install == first && l.Now("kart").entry.runner == "mine"));
    CHECK(l.store.entries.size() == 1);

    // installed, both are there; the third is a mod for the second's recomp, and takes that one's place
    REQUIRE(l.service->UseApp("kart", "racersmp", &error));
    l.Compose();
    const fs::path second = l.Now("kart").entry.install;
    fs::create_directories(second / "mods" / "racers");
    for (const std::string &f : {std::string("kart") + kExe, std::string("built.bin")}) std::ofstream(second / f) << "x";
    std::ofstream(second / "recomplauncher.json") << Changed(kRecomp, "InfinityMP/kart", "ann/kart");
    std::ofstream(second / "mods" / "racers" / "mod.json") << R"({"version":"1.2.0"})";
    CHECK(l.Now("kart").facts.installed);
    REQUIRE(l.service->UseApp("kart", "kartmp", &error));
    l.Compose();
    CHECK(l.store.entries.size() == 2);
    REQUIRE(l.service->UseApp("kart", "rallymp", &error));
    CHECK_FALSE(fs::exists(second / "mods" / "racers"));
    CHECK(fs::exists(first / "mods" / "kartmp"));
    l.Compose();
    CHECK((l.Now("kart").entry.install == second && l.Now("kart").facts.game->infinity.mod->app == "rallymp" && l.store.entries.size() == 2));
    // no uninstall of one takes what is the other's, and the library moves whole
    std::ofstream(l.root / "copy.iso") << "x";
    for (LibraryEntry &e : l.store.entries) e.copy = l.root / "copy.iso";
    REQUIRE(l.Now("kart").entry.copy == l.root / "copy.iso");
    CHECK(l.service->PreviewUninstall("kart").copy_blocker == "unsafe"); // both were set up from it
    uint64_t bytes = 0;
    CHECK(l.service->LibraryMovePlan(l.root / "elsewhere", &bytes).size() == 1); // the first is in a folder of the player's
    // taken off Home, the other one is there
    CHECK(l.service->Remove("kart"));
    CHECK((l.service->Switched("kart") && l.store.apps.at("kart") == "kartmp"));
    l.Compose();
    CHECK((l.Now("kart").ReadyToPlay() && l.Now("kart").entry.install == first));
    CHECK(l.service->Remove("kart"));
    CHECK((!l.service->Switched("kart") && l.store.apps.empty() && l.service->Find("kart") == nullptr));
    GameLibrary::UseLibraryRoot({});
}

TEST_CASE("live library: a mod from before the games came as apps goes on as its app's") {
    Launcher l("live-adopt");
    const fs::path install = l.Install("kart", "kart", kRecomp), own = install / "mods" / "kartmp";
    fs::create_directories(own);
    std::ofstream(own / "mod.json") << R"({"version":"2.0.0"})";
    const std::string manifest = Changed(kKart, "\"needs_rebuild\":true,", "");
    l.apps = {App("kartmp", "2.0.0", manifest)};
    l.Compose();
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty()); // the same version: nothing to do
    CHECK(l.store.apps.at("kart") == "kartmp");
    l.apps = {App("kartmp", "2.1.0", manifest)};
    l.Compose();
    REQUIRE(l.service->Plan("kart").mod);
    MakeZip(l.downloads.source, {{"kartmp/mod.json", R"({"version":"2.1.0"})"}});
    REQUIRE(l.SetUp("kart").phase == SetupSnapshot::Phase::Done);
    CHECK(l.Now("kart").facts.mod_sha256 == Hash(kHere));
    CHECK(l.service->Plan("kart").Empty());
}

TEST_CASE("live library: a whole recomp is installed and updated as approved, and one taken back does not start") {
    Launcher l("live-whole");
    const std::string whole = R"({"format":1,"name":"Smash","version_file":"VERSION","update_rebuilds":false,
      "recomp":{"format":1,"name":"Smash","repo":"InfinityMP/smash","start":{"program":["smash.exe","smash"]}}})";
    const auto version = [&](const std::string &v, char hash) {
        DescribedApp a = App("smashmp", v, whole);
        a.build.repo = "InfinityMP/smash";
        for (ApprovedFile &f : a.build.files) f.sha256 = Hash(hash);
        return a;
    };
    l.apps = {version("1.1.0", 'c')};
    l.Compose();
    CHECK(l.service->PlanFresh("sgdb-79").blocker.empty());
    CHECK(l.service->PlanFresh("sgdb-79").package->sha256 == Hash('c'));
    l.list.list = {}; // today's list has nothing of it
    CHECK(l.service->PlanFresh("sgdb-79").blocker == "not-approved");

    const char *smash = R"({"format":1,"name":"Smash","repo":"InfinityMP/smash","start":{"program":["smash.exe","smash"]}})";
    const fs::path install = l.Install("sgdb-79", "smash", smash);
    std::ofstream(install / "VERSION") << "1.0.0";
    l.Compose();
    CHECK(l.Now("sgdb-79").facts.version == "1.0.0");
    REQUIRE(l.service->Plan("sgdb-79").package); // an install from before, of the repository the launcher kept up to date
    CHECK(l.service->Plan("sgdb-79").package->sha256 == Hash('c'));
    MakeZip(l.downloads.source, {{"VERSION", "1.1.0"}, {std::string("smash") + kExe, "y"}, {"recomplauncher.json", smash}});
    REQUIRE(l.SetUp("sgdb-79").phase == SetupSnapshot::Phase::Done);
    CHECK(l.downloads.hashes == std::vector<std::string>{Hash('c')});
    CHECK(l.Now("sgdb-79").facts.version == "1.1.0");
    CHECK(l.service->Plan("sgdb-79").Empty());
    CHECK(l.Now("sgdb-79").ReadyToPlay());

    // a version the player chose stays; then that one is taken back
    ReleaseAsset theirs = l.catalog->Find("sgdb-79")->infinity.PackageFor(Platform::WindowsX64)->assets.front();
    theirs.sha256 = Hash('d'), theirs.tag = "v1.0.5";
    l.service->ChooseRelease("sgdb-79", theirs, ChosenBy::PlayerHeld);
    CHECK(l.service->Plan("sgdb-79").blocker.empty()); // not a checked one: theirs to choose
    MakeZip(l.downloads.source, {{"VERSION", "1.0.5"}});
    REQUIRE(l.SetUp("sgdb-79").phase == SetupSnapshot::Phase::Done);
    CHECK(l.service->Plan("sgdb-79").Empty());
    std::string error;
    TakenBack taken;
    taken.app = "smashmp", taken.sha256 = {Hash('d')}, taken.reason = "It crashes.";
    l.list.list.taken_back = {taken};
    CHECK(l.service->Approval("sgdb-79").taken_back);
    CHECK_FALSE(l.service->Play("sgdb-79", {}, &error));
    CHECK(error == "taken-back");
    REQUIRE(l.service->Plan("sgdb-79").package); // the approved one is the way on
    CHECK(l.service->Plan("sgdb-79").package->sha256 == Hash('c'));
    taken.sha256.clear(), taken.paused = true;
    l.list.list.taken_back = {taken};
    CHECK_FALSE(l.service->Play("sgdb-79", {}, &error));
    CHECK(l.service->Plan("sgdb-79").Empty());
    CHECK(l.processes.started == 0);
}

// The network's own games, as the files made for their apps' releases describe them (INFINITY_TEST_OWN: <app>/infinity.json and its
// texts): the very games of data/games.
TEST_CASE("live library: our games are the same from their apps" * doctest::skip(!std::getenv("INFINITY_TEST_OWN"))) {
    const PackSet &ours = infinity::app::EmbeddedPacks(), none;
    const auto moved = [](std::string_view of) { // the repositories have another owner since
        std::string text(of);
        for (size_t at = 0; (at = text.find("\"InfinityMP/", at)) != std::string::npos;) text.replace(at, 12, "\"anarqz/");
        return text;
    };
    std::vector<DescribedApp> apps;
    AppTextsByApp texts;
    for (const FirstApp &f : AppsFromBefore()) {
        CAPTURE(f.app);
        const fs::path folder = fs::path(std::getenv("INFINITY_TEST_OWN")) / f.app;
        DescribedApp a = App(std::string(f.app), "9.9.9", Read(folder / "infinity.json"));
        const json::Doc doc(a.manifest);
        if (!json::Get(doc.Root(), "mod") && json::Get(doc.Root(), "packages")) a.build.files.clear(); // in somebody else's release
        std::string why;
        CHECK_MESSAGE(ReadableManifest(a.build, a.manifest, "99.0.0", &why), why);
        if (const auto file = TextsFile(a.manifest)) {
            CHECK(CheckTexts(*file, folder / file->name) == "");
            texts.emplace(f.app, std::make_shared<const AppTexts>(ReadAppTexts(Read(folder / file->name))));
        }
        a.build.steamgriddb = f.steamgriddb;
        apps.push_back(std::move(a));
    }
    const LiveLibrary live = MergeLive(none, apps, {});
    CHECK(live.left_out.empty());
    CHECK(live.packs.Games().size() == AppsFromBefore().size());
    std::map<std::string, std::map<std::string, std::string>> words; // by game and language, a line each
    const GameWords game_words(live, texts);
    for (const i18n::GameTextFile &t : game_words.Files()) words[std::string(t.game)][std::string(t.code)] = t.text;
    for (const FirstApp &f : AppsFromBefore()) {
        CAPTURE(f.app);
        const GamePack *before = ours.Find(f.game), *now = live.packs.Find(f.game);
        REQUIRE(before);
        REQUIRE(now);
        const json::Doc recomp_before(moved(before->files.recomplauncher_json)), recomp_now(moved(now->files.recomplauncher_json));
        CHECK(yyjson_equals(recomp_before.Root(), recomp_now.Root()));
        const json::Doc was(moved(before->files.infinity_json)), is(moved(now->files.infinity_json));
        // a folder of the player's that says it is of the repository's old name is the game as it was
        const auto profile_before = ParseInfinityProfile(before->files.infinity_json, nullptr), profile_now = ParseInfinityProfile(now->files.infinity_json, nullptr);
        REQUIRE((profile_before && profile_now));
        for (const std::string &repo : profile_before->accepted_repos) {
            const auto &accepted = profile_now->accepted_repos;
            CHECK_MESSAGE(std::find(accepted.begin(), accepted.end(), repo) != accepted.end(), repo);
        }
        size_t i, n;
        yyjson_val *key, *value;
        yyjson_obj_foreach(was.Root(), i, n, key, value) {
            const std::string name = json::Str(key);
            CAPTURE(name);
            if (name == "min_launcher" || name == "accepted_repos") continue; // the recomp's own name is added to those
            if (name == "mod") { // but for whose it is, and its file
                size_t j, m;
                yyjson_val *k, *v;
                yyjson_obj_foreach(value, j, m, k, v)
                    if (const std::string what = json::Str(k); what != "app" && what != "version" && what != "asset") CHECK_MESSAGE(yyjson_equals(v, json::Get(json::Get(is.Root(), "mod"), what.c_str())), what);
            } else if ((name != "repo" && name != "version" && name != "packages") || json::Get(json::Doc(apps[static_cast<size_t>(&f - AppsFromBefore().data())].manifest).Root(), "packages")) {
                CHECK(yyjson_equals(value, json::Get(is.Root(), name.c_str())));
            }
        }
        for (const auto &[code, text] : before->texts) {
            if (code == "en") continue;
            const i18n::LangCatalog had = i18n::LangCatalog::Parse(text), has = i18n::LangCatalog::Parse(words[std::string(f.game)][code]);
            CHECK(had.Size() == has.Size());
            had.ForEach([&](const std::string &k, const std::string &v) { CHECK_MESSAGE(has.Find(k) == std::optional<std::string_view>(v), code, " ", k); });
        }
    }
}

// The whole way, as library.ps1 of the maintainers runs it: an Identity Provider's list and manifests over the network, the
// games they make, and those named installed from files in a folder as if they were downloaded.
TEST_CASE("live library: from a running Identity Provider" * doctest::skip(!std::getenv("INFINITY_TEST_IDENTITY") || !std::getenv("INFINITY_TEST_SEAL_KEY"))) {
    const std::string identity = std::getenv("INFINITY_TEST_IDENTITY");
    const fs::path files = std::getenv("INFINITY_TEST_FILES");
    Launcher l("live-running");
    std::vector<std::string> errors;
    if (const char *folder = std::getenv("INFINITY_TEST_LIBRARY")) l.library = ReadPackFolder(folder, &errors);
    REQUIRE(errors.empty());
    l.first = AppsFromBefore();
    ApprovedMods mods([&] { return FetchApproved(identity); }, l.root / "approved-mods.json", Seals(std::getenv("INFINITY_TEST_SEAL_KEY")),
                      [&](const std::string &app, const std::string &sha256) { return FetchApprovedManifest(identity, app, sha256); }, "99.0.0");
    mods.Ask();
    mods.Wait(std::chrono::seconds(20));
    REQUIRE(mods.Snapshot().phase == update::AskPhase::Known);
    REQUIRE(mods.Snapshot().apps);
    l.apps = *mods.Snapshot().apps;
    l.Compose();
    for (const auto &[app, why] : l.live->left_out) std::printf("left out %s: %s\n", app.c_str(), why.c_str());
    for (const auto &[game, options] : l.live->options)
        for (const ModOption &o : options) std::printf("%s: %s of %s%s%s\n", game.c_str(), o.name.c_str(), o.author.c_str(), o.trusted ? "" : " (community)", o.in_use ? " *" : "");
    std::string wanted = std::getenv("INFINITY_TEST_INSTALL"); // "game,game"
    for (size_t at = 0; at < wanted.size();) {
        const size_t end = std::min(wanted.find(',', at), wanted.size());
        const std::string game = wanted.substr(at, end - at);
        at = end + 1;
        REQUIRE(l.catalog->Find(game));
        const LibraryGame *there = l.service->Find(game);
        if (!there) {
            LibraryEntry e;
            e.game_id = game, e.install = l.root / game;
            l.store.entries.push_back(e);
            l.Compose();
        }
        const SetupPlan plan = l.service->PlanFresh(game);
        REQUIRE_MESSAGE(plan.package, plan.blocker);
        l.downloads.source = files / plan.package->name;
        REQUIRE(fs::exists(l.downloads.source));
        CHECK(system::Sha256File(l.downloads.source) == plan.package->sha256);
        if (const auto community = l.service->AskCommunity(game)) {
            std::printf("%s: a community mod of %s\n", community->name.c_str(), community->developer.c_str());
            CHECK(l.service->AgreeToCommunity(*community));
        }
        l.SetUp(game.c_str());
        CHECK(l.Now(game.c_str()).ReadyToPlay());
        std::printf("installed %s %s\n", game.c_str(), l.Now(game.c_str()).facts.version.c_str());
    }
}
