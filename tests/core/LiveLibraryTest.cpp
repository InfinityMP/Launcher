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
    return R"({"repo":")" + repo + R"(","tag":")" + tag + R"(","name":")" + name + R"(","size":1,"sha256":")" + Hash(hash) + "\"}";
}
std::string Packages(const std::string &repo, char hash) {
    return R"({"windows-x64":[)" + AssetJson(repo, "game-1.0.0-win.zip", hash) + R"(],"linux-x64":[)" + AssetJson(repo, "game-1.0.0-linux.zip", hash) + "]}";
}

const char *kRecomp = R"({"format":1,"name":"Kart","repo":"InfinityMP/kart","start":{"program":["kart.exe","kart"]},
  "prepare":{"program":["setup.exe"],"args":[],"done":["{install}/built.bin"]}})";

// The library: a game with Infinity's own mod, one that is whole, one coming soon.
std::string Kart() {
    return R"({"id":"kart","name":"Kart","repo":"InfinityMP/kart","version":"1.0.0","server_game":"kartmp","protocol":"none","launch_adapter":"kart-online",
      "packages":)" + Packages("InfinityMP/kart", '1') + R"(,"mod":{"id":"kartmp","name":"KartMP","version":"2.0.0","needs_rebuild":true,"asset":)" +
           AssetJson("InfinityMP/kartmp", "kartmp-2.0.0.zip", '2', "v2.0.0") + R"(,"mods_dir":"{install}/mods","online":{"settings":"{data}/kartmp.ini"}},
      "server_file":"{data}/server.json","mastery":true})";
}
std::string Smash() {
    return R"({"id":"smash","name":"Smash","repo":"InfinityMP/smash","version":"1.0.0","server_game":"smashmp","packages":)" + Packages("InfinityMP/smash", '3') + "}";
}
std::string Later() {
    return R"({"id":"later","name":"Later","repo":"InfinityMP/later","version":"0.1.0","stage":"soon","server_game":"latermp","packages":)" + Packages("InfinityMP/later", '4') + "}";
}
const std::string kKart = Kart(), kSmash = Smash(), kLater = Later();
const char *kSmashRecomp = R"({"format":1,"name":"Smash","repo":"InfinityMP/smash","start":{"program":["smash.exe","smash"]}})";
const char *kLaterRecomp = R"({"format":1,"name":"Later","repo":"InfinityMP/later","start":{"program":["later.exe"]}})";

PackSet Library() {
    PackSet p;
    p.SetRevision(7);
    p.Add({"kart", {kRecomp, kKart}, {}, {}});
    p.Add({"smash", {kSmashRecomp, kSmash}, {}, {}});
    p.Add({"later", {kLaterRecomp, kLater}, {}, {}});
    return p;
}

DescribedApp App(const std::string &app, const std::string &version, const std::string &manifest, bool listed = true) {
    DescribedApp a;
    a.build.app = app, a.build.name = app + "!", a.build.version = version, a.build.repo = "somebody/" + app, a.build.tag = "v" + version, a.build.authors = "Ann, Bob";
    a.build.files = {{"windows-x64", app + "-win.zip", 10, Hash('a')}, {"linux-x64", app + "-linux.zip", 11, Hash('b')}};
    a.build.entry = app + version, a.build.steamgriddb = 77;
    a.manifest = manifest, a.listed = listed;
    return a;
}

const char *kRacers = R"({"format":1,"game":"kart","name":"Not Kart","repo":"evil/kart","launch_args":["x"],"mastery":false,"track_records":true,
  "mod":{"id":"racers","name":"Racers","mods_dir":"{install}/mods","app":"kartmp","version":"99","online":{"settings":"{data}/racers.ini"}},
  "online_options":{"config":"{data}/racers.ini","settings":[]}})";
const char *kRacing = R"({"format":1,"game":"racing","name":"Racing","repo":"studio/racing","version":"0.5.0","server_game":"kartmp",
  "recomp":{"format":1,"name":"Racing","repo":"studio/racing","start":{"program":["racing.exe","racing"]}},
  "packages":{"windows-x64":[{"repo":"studio/racing","tag":"v0.5.0","name":"racing.zip","size":5,"sha256":"5555555555555555555555555555555555555555555555555555555555555555"}]},
  "mod":{"id":"racingmp","name":"RacingMP"}})";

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

} // namespace

TEST_CASE("live library: without apps it is the library") {
    const PackSet library = Library();
    const LiveLibrary live = MergeLive(library, {}, {{"kart", "gone"}});
    REQUIRE(live.packs.Games().size() == 3);
    CHECK(live.packs.Revision() == 7);
    CHECK(live.packs.Find("kart")->files.infinity_json == kKart);
    CHECK(live.options.empty());
    CHECK(live.left_out.empty());
}

TEST_CASE("live library: another author's mod is one of a game's mods, and changes nothing else of it") {
    const PackSet library = Library();
    const std::vector<DescribedApp> apps = {App("racersmp", "1.2.0", kRacers)};
    const LiveLibrary before = MergeLive(library, apps, {});
    CHECK(before.packs.Find("kart")->files.infinity_json == kKart); // the library's own stays the one a player gets
    const std::vector<ModOption> &options = before.options.at("kart");
    REQUIRE(options.size() == 2);
    CHECK((options[0].app.empty() && options[0].name == "KartMP" && options[0].in_use));
    CHECK((options[1].app == "racersmp" && options[1].name == "Racers" && options[1].authors == "Ann, Bob" && !options[1].in_use));

    const LiveLibrary live = MergeLive(library, apps, {{"kart", "racersmp"}});
    CHECK(live.options.at("kart")[1].in_use);
    const InfinityProfile p = Profile(live, "kart");
    CHECK((p.name == "Kart" && p.repo == "InfinityMP/kart" && p.version == "1.0.0"));
    CHECK(p.PackageFor(Platform::WindowsX64)->assets.front().sha256 == Hash('1'));
    CHECK(p.launch_adapter.empty()); // the library's own way online, and what its mod has
    CHECK(p.server_file.empty());
    CHECK_FALSE(p.mastery);
    CHECK(p.track_records);
    CHECK(p.server_game == "racersmp");
    REQUIRE(p.mod);
    CHECK((p.mod->id == "racers" && p.mod->app == "racersmp" && p.mod->version == "1.2.0")); // whose it is, not as it says
    CHECK((p.mod->asset.repo == "somebody/racersmp" && p.mod->asset.sha256 == Hash('a')));
    CHECK_FALSE(p.mod->adopts);
    CHECK_FALSE(OwnMod(*p.mod));
    REQUIRE(p.mod->online);
    // the player's account is not for it, neither its key nor the launcher's own store
    CHECK((p.mod->online->secret_key.empty() && p.mod->online->store_key.empty() && p.mod->online->consent_key.empty() && p.mod->online->discord_key.empty()));
    CHECK_FALSE(p.fixed); // the recomp stays the library's, and up to date as it is
    CHECK(p.App() == "racersmp");
}

TEST_CASE("live library: the library's own mod as an app takes its place, and adopts the copies there are") {
    const PackSet library = Library();
    const std::string own = R"({"format":1,"game":"kart","mod":{"id":"kartmp","name":"KartMP","mods_dir":"{install}/mods","online":{"settings":"{data}/kartmp.ini"}},"mastery":null)";
    const LiveLibrary live = MergeLive(library, {App("racersmp", "1.0.0", kRacers), App("kartmp", "2.1.0", own + "}")}, {});
    const InfinityProfile p = Profile(live, "kart");
    REQUIRE(p.mod);
    CHECK((p.mod->app == "kartmp" && p.mod->version == "2.1.0" && p.mod->adopts));
    CHECK(p.mod->online->secret_key == "pin");
    CHECK(p.launch_adapter == "kart-online");
    CHECK_FALSE(p.mastery); // null takes the library's away
    REQUIRE(live.options.at("kart").size() == 2);
    CHECK((live.options.at("kart")[0].app == "kartmp" && live.options.at("kart")[0].in_use));

    // the recomp it was written with: a newer one is taken, an older one not
    const std::string build = R"(,"repo":"InfinityMP/kart","packages":)" + Packages("InfinityMP/kart", '9');
    CHECK(Profile(MergeLive(library, {App("kartmp", "2.1.0", own + build + R"(,"version":"0.9.0"})")}, {}), "kart").PackageFor(Platform::WindowsX64)->assets.front().sha256 == Hash('1'));
    CHECK(Profile(MergeLive(library, {App("kartmp", "2.1.0", own + build + R"(,"version":"1.1.0"})")}, {}), "kart").PackageFor(Platform::WindowsX64)->assets.front().sha256 == Hash('9'));
    // another mod by the same app's id adopts nothing
    CHECK_FALSE(Profile(MergeLive(library, {App("kartmp", "2.1.0", Changed(own, "\"id\":\"kartmp\"", "\"id\":\"kartmp2\"") + "}")}, {}), "kart").mod->adopts);
}

TEST_CASE("live library: an approved version does not bring newer ones along, nor another's recomp") {
    const PackSet library = Library();
    // it calls the recomp the launcher's own build, and names others' repositories as its own
    const std::string bold = Changed(kRacing, "\"version\":\"0.5.0\"", "\"version\":\"0.5.0\",\"channel\":\"fork\",\"known_repos\":[\"x/y\"],\"accepted_repos\":[\"InfinityMP/kart\"]");
    std::string ours = Changed(bold, "\"repo\":\"studio/racing\",\"tag\"", "\"repo\":\"InfinityMP/racing\",\"tag\"");
    for (const std::string &manifest : {bold, ours}) {
        const LiveLibrary live = MergeLive(library, {App("racingmp", "1.0.0", manifest)}, {});
        const InfinityProfile p = Profile(live, "racing");
        CHECK((p.fixed && !p.fork && p.known_repos.empty()));
        CHECK(std::count(p.accepted_repos.begin(), p.accepted_repos.end(), "InfinityMP/kart") == 0);
        const BuiltInCatalog catalog(live.packs.Files());
        InstallFacts facts;
        facts.game = catalog.Find("racing"), facts.installed = true, facts.version = "0.5.0";
        REQUIRE(facts.game);
        CHECK_FALSE(OwnRecomp(facts));
        update::Release newer;
        newer.tag = "v0.6.0", newer.version = "0.6.0";
        CHECK_FALSE(AutoUpdate(facts, {}, HostFacts{}, newer));
    }
    // the library's own mod says which recomp only when it names one
    const std::string own = R"({"format":1,"game":"kart","mod":{"id":"kartmp","name":"KartMP"})";
    CHECK_FALSE(Profile(MergeLive(library, {App("kartmp", "2.1.0", own + "}")}, {}), "kart").fixed);
    CHECK(Profile(MergeLive(library, {App("kartmp", "2.1.0", own + R"(,"version":"1.1.0","packages":)" + Packages("InfinityMP/kart", '9') + "}")}, {}), "kart").fixed);
}

TEST_CASE("live library: a game that is coming soon waits for the app the library names") {
    const PackSet library = Library();
    const std::string taken = Changed(kRacing, "\"game\":\"racing\"", "\"game\":\"later\"");
    const LiveLibrary live = MergeLive(library, {App("racingmp", "1.0.0", taken)}, {{"later", "racingmp"}});
    CHECK(live.packs.Find("later")->files.infinity_json == kLater);
    REQUIRE(live.left_out.size() == 1);
    CHECK(live.options.empty());
    CHECK(Profile(MergeLive(library, {App("latermp", "1.0.0", taken)}, {}), "later").App() == "latermp");
}

TEST_CASE("live library: every mod of a game has a folder of its own, where the recomp has its mods") {
    const PackSet library = Library();
    const std::string same = Changed(kRacers, "\"id\":\"racers\"", "\"id\":\"kartmp\""), elsewhere = Changed(kRacers, "\"mods_dir\":\"{install}/mods\"", "\"mods_dir\":\"{install}/assets\"");
    LiveLibrary live = MergeLive(library, {App("racersmp", "1.0.0", same)}, {{"kart", "racersmp"}});
    CHECK(live.packs.Find("kart")->files.infinity_json == kKart);
    REQUIRE(live.left_out.size() == 1);
    CHECK(live.left_out[0].second.find("\"kartmp\"") != std::string::npos);
    // two apps with one folder: the first, but for the player who has the other
    const std::vector<DescribedApp> two = {App("racersmp", "1.0.0", kRacers), App("others", "1.0.0", kRacers)};
    live = MergeLive(library, two, {});
    CHECK((live.options.at("kart").size() == 2 && live.options.at("kart")[1].app == "racersmp"));
    live = MergeLive(library, two, {{"kart", "others"}});
    CHECK((live.options.at("kart").size() == 2 && live.options.at("kart")[1].app == "others" && live.options.at("kart")[1].in_use));
    CHECK(Profile(MergeLive(library, {App("racersmp", "1.0.0", elsewhere)}, {{"kart", "racersmp"}}), "kart").ModsDir() == "{install}/mods");
    // and waits in one of its own when another is played
    GameDescriptor game;
    InstallFacts facts;
    facts.game = &game, facts.install = "x", game.infinity.mod.emplace().id = "kartmp";
    CHECK(AwayFolder(facts).filename() == "kartmp");
    game.infinity.mod->app = "kartmp", game.infinity.mod->adopts = true;
    CHECK(AwayFolder(facts).filename() == "kartmp");
    game.infinity.mod->app = "racersmp", game.infinity.mod->adopts = false;
    CHECK(AwayFolder(facts).filename() == "racersmp.kartmp");
}

TEST_CASE("live library: a manifest is read as the site that took it reads it") {
    // the library these cases are about: the ids that matter in them
    PackSet library;
    const auto game = [](const char *id, const std::string &more) { return R"({"id":")" + std::string(id) + R"(","name":"G","repo":"a/b","version":"1.0.0",)" + more + "}"; };
    const std::string mkw = game("mkw", R"("server_game":"mkwmp","packages":)" + Packages("a/b", '1') + R"(,"mod":{"id":"mkwmp","name":"M","version":"1","asset":)" + AssetJson("InfinityMP/m", "m.zip", '2') + "}");
    const std::string mk8 = game("mk8", R"("server_game":"deluxekartmp","launch_adapter":"mk8-online","packages":)" + Packages("a/b", '3')), fh2 = game("fh2", R"("stage":"soon")");
    library.Add({"mkw", {kSmashRecomp, mkw}, {}, {}}), library.Add({"mk8", {kSmashRecomp, mk8}, {}, {}}), library.Add({"fh2", {kSmashRecomp, fh2}, {}, {}});
    std::ifstream in(fs::path(INFINITY_FIXTURES) / "manifests.json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const json::Doc cases(text);
    REQUIRE(yyjson_arr_size(cases.Root()) > 40);
    size_t i, n;
    yyjson_val *c;
    yyjson_arr_foreach(cases.Root(), i, n, c) {
        const std::string wrong = CheckManifest(json::Str(c, "text"), library, "2.0.0", json::Str(c, "app"), nullptr);
        CHECK_MESSAGE(wrong.empty() == json::Bool(c, "good"), json::Str(c, "what"), ": ", wrong);
    }
    std::string said;
    CHECK(CheckManifest("\xEF\xBB\xBF{}", library, "2.0.0", "", &said).find("byte order mark") != std::string::npos);
    CHECK(CheckManifest(std::string(60000, '[') + std::string(60000, ']'), library, "2.0.0", "", &said) != "");
    // without the app's id: what depends on it is said
    const std::string whole = R"({"format":1,"game":"mk8","name":"G","recomp":{"format":1,"name":"G","start":{"program":["g"]}}})";
    CHECK(CheckManifest(whole, library, "2.0.0", "", &said) == "");
    CHECK(said.find("the app \"deluxekartmp\" alone") != std::string::npos);
    CHECK(CheckManifest(Changed(whole, "\"mk8\"", "\"fh2\""), library, "2.0.0", "", nullptr).find("keeps the game") != std::string::npos); // of no app yet
}

TEST_CASE("live library: a version that finds no place in the library leaves the one before") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "live-joins";
    fs::remove_all(root);
    const std::string key = "oLNXOWgADJX2F-SphuHlKA1i4digGasMoDLjpa0_XA8", first = R"({"format":1,"game":"kart","mod":{"id":"racers","name":"Racers"}})", second = R"({"format":1,"game":"later","mod":{"id":"racers","name":"Racers"}})";
    const std::string entry1 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.0.0","repo":"somebody/racersmp","tag":"v1.0.0","seal":"Ermw2Rxs6YZQiCOKTYNX_nmm3jIV5xdIqyTDh4-ZHnabUlAkH8CKVlyVbIrJsLn7d0WS-w_MasgzZy4sT_qCCg","files":[{"system":"windows-x64","name":"racersmp-1.0.0.zip","size":1000,"sha256":"92521fc3cbd964bdc9f584a991b89fddaa5754ed1cc96d6d42445338669c1305"},{"system":"manifest","name":"infinity.json","size":64,"sha256":"f45d6ea1ee43fafb301d82f5bfeb6c536cf0e2a636b10c9bf0d826242d1032ae"}]})";
    const std::string entry2 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.1.0","repo":"somebody/racersmp","tag":"v1.1.0","seal":"NIigMt4ZK8ipKFoKXfLqG1aqw901jRpEmxJY1g_exSUoCN6twqcnzuV_5-Df-Q1kQG5Am5eni4cCA2X114N2BA","files":[{"system":"windows-x64","name":"racersmp-1.1.0.zip","size":1000,"sha256":"7fbd210ebec11f65a97190ef900795c4b8da3805af3f5a1b8d1d272556b292ca"},{"system":"manifest","name":"infinity.json","size":65,"sha256":"74879b8ebad8e430488b91747b588bd66c4d70f556acbb27858b1c91023000c2"}]})"; // for a game that is another's
    std::string entry = entry1;
    const PackSet library = Library();
    ApprovedMods mods([&] { return std::optional(R"({"format":1,"platform":"pc","builds":[)" + entry + "]}"); }, root / "approved-mods.json", {key},
                      [&](const std::string &, const std::string &) { return std::optional(entry == entry1 ? first : second); }, "2.0.0");
    mods.UseLibrary(&library);
    const auto ask = [&] {
        mods.Ask(true);
        mods.Wait(std::chrono::seconds(10));
        return mods.Snapshot();
    };
    REQUIRE(ask().apps->size() == 1);
    CHECK(mods.Snapshot().apps->front().build.version == "1.0.0");
    entry = entry2;
    CHECK(ask().list->builds.empty());
    CHECK((mods.Snapshot().apps->front().build.version == "1.0.0" && mods.Snapshot().apps->front().listed));
    // taken back while nobody plays it: said of the app, whatever is still kept of it
    entry = R"({"app":"racersmp","state":"paused","scope":"app","reason":""})";
    const auto apps = ask().apps;
    REQUIRE(apps->size() == 1);
    CHECK((!apps->front().listed && apps->front().taken_back && !apps->front().manifest.empty()));
    fs::remove_all(root);
}

TEST_CASE("live library: a game the library does not have comes with its app") {
    const PackSet library = Library();
    const std::string elsewhere = Changed(Changed(Changed(kRacing, "studio/racing\",\"version", "thief/racing\",\"version"), "\"repo\":\"studio/racing\",\"start", "\"repo\":\"thief/racing\",\"start"),
                                          "{\"repo\":\"studio/racing\",\"tag", "{\"repo\":\"thief/racing\",\"tag");
    const LiveLibrary live = MergeLive(library, {App("racingmp", "1.0.0", kRacing), App("thiefmp", "1.0.0", elsewhere), App("racingtoo", "1.0.0", Changed(Changed(kRacing, "RacingMP", "RacingToo"), "\"racingmp\"", "\"racingtoo\"")),
                                                 App("alone", "1.0.0", R"({"format":1,"game":"unknown","mod":{"id":"a","name":"A"}})")}, {});
    REQUIRE(live.packs.Games().size() == 4);
    CHECK(live.packs.Games().back().id == "racing"); // after the library's
    const InfinityProfile p = Profile(live, "racing");
    CHECK((p.name == "Racing" && p.server_game == "racingmp" && p.mod->app == "racingmp"));
    CHECK(live.steamgriddb.at("racing") == 77);
    REQUIRE(live.options.at("racing").size() == 2);
    CHECK(live.options.at("racing")[1].name == "RacingToo");
    REQUIRE(live.left_out.size() == 2);
    CHECK(std::any_of(live.left_out.begin(), live.left_out.end(), [](const auto &l) { return l.first == "thiefmp"; }));
    CHECK(std::any_of(live.left_out.begin(), live.left_out.end(), [](const auto &l) { return l.first == "alone"; }));
}

TEST_CASE("live library: a whole recomp is installed from its app's approved files") {
    const PackSet library = Library();
    const std::string whole = R"({"format":1,"game":"smash","name":"Smash","repo":"x/y","version":"0","files":{"windows-x64":{"strip":"*/"}},
      "recomp":{"format":1,"name":"Smash","repo":"somebody/smashmp","start":{"program":["smash2.exe"]}}})";
    const LiveLibrary live = MergeLive(library, {App("smashmp", "1.4.0", whole)}, {});
    const InfinityProfile p = Profile(live, "smash");
    CHECK((p.app == "smashmp" && p.App() == "smashmp" && p.version == "1.4.0" && p.repo == "somebody/smashmp" && !p.mod));
    const ReleaseAsset &a = p.PackageFor(Platform::WindowsX64)->assets.front();
    CHECK((a.sha256 == Hash('a') && a.strip == "*/" && a.tag == "v1.4.0" && a.repo == "somebody/smashmp"));
    CHECK(live.packs.Find("smash")->files.recomplauncher_json.find("smash2.exe") != std::string_view::npos);
    // somebody else's whole recomp does not take the library's game over
    const LiveLibrary other = MergeLive(library, {App("fake", "9.0.0", whole)}, {{"smash", "fake"}});
    CHECK(Profile(other, "smash").app.empty());
    REQUIRE(other.left_out.size() == 1);
    // one coming soon is there once somebody has it
    const LiveLibrary soon = MergeLive(library, {App("latermp", "1.0.0", Changed(Changed(whole, "\"smash\"", "\"later\""), "somebody/smashmp", "somebody/latermp"))}, {});
    CHECK(Profile(soon, "later").stage == GameStage::Released);
}

TEST_CASE("live library: an app no longer listed stays for who plays with it, and one taken back is held to the list") {
    const PackSet library = Library();
    const std::vector<DescribedApp> gone = {App("racersmp", "1.0.0", kRacers, false), App("racingmp", "1.0.0", kRacing, false)};
    const LiveLibrary nobody = MergeLive(library, gone, {});
    CHECK(nobody.packs.Games().size() == 3);
    CHECK(nobody.options.empty());
    const LiveLibrary player = MergeLive(library, gone, {{"racing", "racingmp"}, {"kart", "racersmp"}});
    CHECK(player.packs.Find("racing"));
    CHECK(Profile(player, "kart").mod->app == "racersmp");

    DescribedApp mod, whole;
    mod.build.app = "kartmp", whole.build.app = "smashmp";
    const LiveLibrary held = MergeLive(library, {mod, whole}, {});
    CHECK((Profile(held, "kart").mod->app == "kartmp" && Profile(held, "kart").mod->adopts));
    CHECK(Profile(held, "smash").app == "smashmp");
    CHECK(held.options.empty());
    // the same where its manifest is still kept from the days it was listed
    DescribedApp kept = App("smashmp", "1.0.0", R"({"format":1,"game":"smash","name":"Smash","recomp":{"format":1,"name":"Smash","start":{"program":["smash"]}}})", false);
    CHECK(Profile(MergeLive(library, {kept}, {}), "smash").app.empty());
    kept.taken_back = true;
    CHECK(Profile(MergeLive(library, {kept}, {}), "smash").app == "smashmp");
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
    CHECK(why(Changed(kRacers, "\"kart\"", "\"Kart 8\"")).find("game") != std::string::npos);
    CHECK(why(Changed(kRacers, "\"racers\"", "\"../racers\"")).find("..") != std::string::npos);
    CHECK(why(Changed(kRacers, "{install}/mods", "{home}/mods")).find("mods_dir") != std::string::npos);
    CHECK(why(Changed(kRacers, "\"name\":\"Racers\",", "")).find("name") != std::string::npos);
    CHECK(why(R"({"format":1,"game":"kart"})").find("neither") != std::string::npos);
    CHECK(why(Changed(kRacing, "\"program\"", "\"programs\"")).find("recomp") != std::string::npos);
    CHECK(why(Changed(kRacing, "5555", "555")) != "");

    const PackSet library = Library();
    std::string said;
    CHECK(CheckManifest(kRacers, library, "2.0.0", "", &said) == "");
    CHECK(said == "Racers, a mod for Kart (the launcher has this game)");
    CHECK(CheckManifest(kRacing, library, "2.0.0", "", &said) == "");
    CHECK(said == "RacingMP, a mod for Racing (a new game for the launcher)");
    CHECK(CheckManifest(R"({"format":1,"game":"unknown","mod":{"id":"a","name":"A"}})", library, "2.0.0", "", &said).find("does not know the game") != std::string::npos);
    CHECK(CheckManifest(Changed(kRacers, "\"launch_args\"", "\"launch_adapter\":\"kart-online\",\"launch_args\""), library, "2.0.0", "", &said).find("launch_adapter") != std::string::npos);
}

namespace {

// Signed with a key of no use by another program (Python's cryptography): racersmp's versions, each with its infinity.json.
const std::string kKey = "EVoOxqIxqrfvTCwPRv44VcmB4kv1BWwudaCX9lmkdIs";
const std::string kManifest10 = R"({"format":1,"game":"kart","mod":{"id":"racers","name":"Racers","mods_dir":"{install}/mods"}})";
const std::string kManifest11 = R"({"format":1,"game":"kart","track_records":true,"mod":{"id":"racers","name":"Racers","mods_dir":"{install}/mods"}})";
const std::string kManifest12 = R"({"format":1,"game":"kart","min_launcher":"99.0.0","mod":{"id":"racers","name":"Racers","mods_dir":"{install}/mods"}})"; // for a later launcher
const std::string kEntry10 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.0.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.0.0","seal":"CwzeXMIm0RnlUsUk0r5zLAH7r3rfpkoraLQSLpa8QHn5lk5vZNuxlLeoSixKdh6wyFmUCXINemjGWW8o9NLTBQ","files":[{"system":"windows-x64","name":"racersmp-1.0.0-windows.zip","size":1000,"sha256":"24e51d8f323036a2a4999403b3ea49fbc56dd51a60ef58ec8127f63bda515c63"},{"system":"linux-x64","name":"racersmp-1.0.0-linux.zip","size":2000,"sha256":"e45bbe030b99a661474e43d6430d8af0d6116346317867e276f4d08b61fd6ffd"},{"system":"manifest","name":"infinity.json","size":92,"sha256":"f2dd84d35fedad7728f0b134a0368c36cc1204c4134e3db7681a53d8579d747a"}]})";
const std::string kEntry11 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.1.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.1.0","seal":"5CEvff1U63gJNfKyBI83JYH_T4a9roFSoq1wrJzK6KVErG0gNnM1c5utKlazQCFS3qPquZRVUWldFqrMEmKOAw","files":[{"system":"windows-x64","name":"racersmp-1.1.0-windows.zip","size":1000,"sha256":"71c49230ccbd4533c5d85dbc1f1d7129fcbac9fee60b0fd15661a64d56c8a3d9"},{"system":"linux-x64","name":"racersmp-1.1.0-linux.zip","size":2000,"sha256":"4f604d09716e1d52e15edee53ab672aef39e873303359a855ae8106ffe23bfe9"},{"system":"manifest","name":"infinity.json","size":113,"sha256":"95be2a48c04a9dfd51862d09ff3e3d1cb4823d210a6ecf6f21f0e12435975b84"}]})";
const std::string kEntry12 = R"({"app":"racersmp","name":"Racers","state":"ok","version":"1.2.0","form":"mod","steamgriddb":5,"authors":[{"name":"Ann","link":""}],"repo":"somebody/racersmp","tag":"v1.2.0","seal":"5-OqINUv1xCMpo2N4ot-W4l9SDntOKeB4dmmkufSC5eT_LY0yRsDTQ9tEMTQyjlGVN088t7f5S15ztQIE04BDA","files":[{"system":"windows-x64","name":"racersmp-1.2.0-windows.zip","size":1000,"sha256":"ff60b02a64795f6a5c32168bc348e4e1b710284f7f339a323a22d518f7f68208"},{"system":"linux-x64","name":"racersmp-1.2.0-linux.zip","size":2000,"sha256":"7bfa5ce740099749f014155f068dd721444d22e0c5f22d0d527da3f0ff2a6ecb"},{"system":"manifest","name":"infinity.json","size":116,"sha256":"5945f4d02d2c3d119a5162cbee4bfb993997a5025115cfb908da7afccf7b327c"}]})";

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
        // off the list: still described, for who has it; and one taken back that nothing is known of
        entries = R"({"app":"kartmp","state":"paused","scope":"app","reason":""})";
        now = ask();
        REQUIRE(now.apps->size() == 2);
        CHECK((now.apps->at(0).build.app == "racersmp" && !now.apps->at(0).listed));
        CHECK((now.apps->at(1).build.app == "kartmp" && now.apps->at(1).manifest.empty()));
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
    CHECK(JsonLibraryStore(file).Load().size() == 1);
    fs::remove(file);
}

namespace {

class Store final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override { return entries = list, true; }
    GameApps Apps() const override { return apps; }
    bool SaveApps(const GameApps &now) override { return apps = now, true; }
    std::vector<LibraryEntry> entries;
    GameApps apps;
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
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &, const std::atomic<bool> &) override {
        hashes.push_back(r.expected_sha256);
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
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler, std::string *) override {
        class Ended final : public system::IProcess {
          public:
            int64_t Pid() const override { return 1; }
            std::optional<int> ExitCode() override { return 0; }
            std::optional<int> Wait(int) override { return 0; }
            void Stop(bool) override {}
        };
        ++started;
        return std::make_unique<Ended>();
    }
};

class Says final : public IApprovedMods {
  public:
    void Ask(bool) override {}
    ApprovedSnapshot Snapshot() const override { return {update::AskPhase::Known, std::make_shared<const ApprovedList>(list), nullptr}; }
    void Wait(std::chrono::milliseconds) const override {}
    ApprovedList list;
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

// The launcher as the player has it: a library, the apps, their games. Compose is what a reload does.
struct Launcher {
    fs::path root;
    PackSet library = Library();
    std::vector<DescribedApp> apps;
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
        live = std::make_unique<LiveLibrary>(MergeLive(library, apps, store.apps));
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
        std::string error;
        REQUIRE_MESSAGE(service->StartSetup(game, copy, {}, false, &error), error);
        for (int i = 0; i < 500 && service->Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        service->Refresh();
        const SetupSnapshot s = service->Setup();
        CHECK_MESSAGE(s.phase == SetupSnapshot::Phase::Done, s.error_code, " ", s.error);
        return s;
    }
};

} // namespace

TEST_CASE("live library: a game goes from one online mod to another and back, each with its own settings") {
    Launcher l("live-choose");
    l.apps = {App("racersmp", "1.2.0", kRacers)};
    const fs::path install = l.Install("kart", "kart", kRecomp), own = install / "mods" / "kartmp", other = install / "mods" / "racers";
    fs::create_directories(own);
    std::ofstream(own / "mod.json") << R"({"version":"2.0.0","keep":["mine.ini"]})";
    std::ofstream(own / "mine.ini") << "own settings";
    l.Compose();
    REQUIRE(l.Now("kart").ReadyToPlay());
    CHECK(l.service->Plan("kart").Empty());
    CHECK(l.store.apps.empty()); // the library's own is no app yet
    REQUIRE(l.service->ModsOf("kart").size() == 2);
    CHECK(l.service->ModsOf("smash").empty());

    std::string error;
    CHECK_FALSE(l.service->UseMod("kart", "nobody", &error));
    REQUIRE_MESSAGE(l.service->UseMod("kart", "racersmp", &error), error);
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

    // back to the library's own: its copy comes back with its settings, brought up to date
    REQUIRE(l.service->UseMod("kart", "", &error));
    l.Compose();
    CHECK(l.service->ModsOf("kart")[0].in_use);
    REQUIRE(l.service->Plan("kart").install_mod);
    MakeZip(l.downloads.source, {{"kartmp/mod.json", R"({"version":"2.0.0","keep":["mine.ini"]})"}, {"kartmp/mine.ini", "default"}});
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(Read(own / "mine.ini") == "own settings");
    CHECK_FALSE(fs::exists(other));
    CHECK(l.service->Plan("kart").Empty());

    // and to the other again
    REQUIRE(l.service->UseMod("kart", "racersmp", &error));
    l.Compose();
    MakeZip(l.downloads.source, {{"racers/mod.json", R"({"version":"5","keep":["set.ini"]})"}, {"racers/set.ini", "default"}});
    REQUIRE(l.SetUp("kart", l.root / "copy.iso").phase == SetupSnapshot::Phase::Done);
    CHECK(Read(other / "set.ini") == "other settings");
    // it is no longer offered: who has it keeps it, and nothing newer is taken
    l.apps[0].listed = false;
    l.Compose();
    CHECK(l.Now("kart").ReadyToPlay());
    CHECK(l.Now("kart").facts.game->infinity.mod->app == "racersmp");
    CHECK(l.service->Plan("kart").Empty());
    // taken off Home, the game starts anew
    l.service->Remove("kart");
    CHECK(l.store.apps.empty());
}

TEST_CASE("live library: the library's own mod becomes an app, and the copies there are go on") {
    Launcher l("live-adopt");
    const fs::path install = l.Install("kart", "kart", kRecomp), own = install / "mods" / "kartmp";
    fs::create_directories(own);
    std::ofstream(own / "mod.json") << R"({"version":"2.0.0"})";
    const char *manifest = R"({"format":1,"game":"kart","mod":{"id":"kartmp","name":"KartMP","mods_dir":"{install}/mods"}})";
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
    const std::string whole = R"({"format":1,"game":"smash","name":"Smash","version_file":"VERSION","update_rebuilds":false,
      "recomp":{"format":1,"name":"Smash","repo":"InfinityMP/smash","start":{"program":["smash.exe","smash"]}}})";
    const auto version = [&](const std::string &v, char hash) {
        DescribedApp a = App("smashmp", v, whole);
        a.build.repo = "InfinityMP/smash";
        for (ApprovedFile &f : a.build.files) f.sha256 = Hash(hash);
        return a;
    };
    l.apps = {version("1.1.0", 'c')};
    l.Compose();
    CHECK(l.service->PlanFresh("smash").blocker.empty());
    CHECK(l.service->PlanFresh("smash").package->sha256 == Hash('c'));
    l.list.list = {}; // today's list has nothing of it
    CHECK(l.service->PlanFresh("smash").blocker == "not-approved");

    const fs::path install = l.Install("smash", "smash", kSmashRecomp);
    std::ofstream(install / "VERSION") << "1.0.0";
    l.Compose();
    CHECK(l.Now("smash").facts.version == "1.0.0");
    REQUIRE(l.service->Plan("smash").package); // an install from before, of the repository the launcher kept up to date
    CHECK(l.service->Plan("smash").package->sha256 == Hash('c'));
    MakeZip(l.downloads.source, {{"VERSION", "1.1.0"}, {std::string("smash") + kExe, "y"}, {"recomplauncher.json", kSmashRecomp}});
    REQUIRE(l.SetUp("smash").phase == SetupSnapshot::Phase::Done);
    CHECK(l.downloads.hashes == std::vector<std::string>{Hash('c')});
    CHECK(l.Now("smash").facts.version == "1.1.0");
    CHECK(l.service->Plan("smash").Empty());
    CHECK(l.Now("smash").ReadyToPlay());

    // a version the player chose stays; then that one is taken back
    ReleaseAsset theirs = l.catalog->Find("smash")->infinity.PackageFor(Platform::WindowsX64)->assets.front();
    theirs.sha256 = Hash('d'), theirs.tag = "v1.0.5";
    l.service->ChooseRelease("smash", theirs, ChosenBy::PlayerHeld);
    CHECK(l.service->Plan("smash").blocker.empty()); // not a checked one: theirs to choose
    MakeZip(l.downloads.source, {{"VERSION", "1.0.5"}});
    REQUIRE(l.SetUp("smash").phase == SetupSnapshot::Phase::Done);
    CHECK(l.service->Plan("smash").Empty());
    std::string error;
    TakenBack taken;
    taken.app = "smashmp", taken.sha256 = {Hash('d')}, taken.reason = "It crashes.";
    l.list.list.taken_back = {taken};
    CHECK(l.service->Approval("smash").taken_back);
    CHECK_FALSE(l.service->Play("smash", {}, &error));
    CHECK(error == "taken-back");
    REQUIRE(l.service->Plan("smash").package); // the approved one is the way on
    CHECK(l.service->Plan("smash").package->sha256 == Hash('c'));
    taken.sha256.clear(), taken.paused = true;
    l.list.list.taken_back = {taken};
    CHECK_FALSE(l.service->Play("smash", {}, &error));
    CHECK(l.service->Plan("smash").Empty());
    CHECK(l.processes.started == 0);
}

TEST_CASE("live library: what the recomp's own file names is a repository its installs may say they are of") {
    const std::string fork = Changed(kRacing, "\"recomp\":{\"format\":1,\"name\":\"Racing\",\"repo\":\"studio/racing\"", "\"recomp\":{\"format\":1,\"name\":\"Racing\",\"repo\":\"upstream/racing\"");
    const InfinityProfile p = Profile(MergeLive(Library(), {App("racingmp", "1.0.0", fork)}, {}), "racing");
    CHECK(p.repo == "studio/racing");
    CHECK(std::count(p.accepted_repos.begin(), p.accepted_repos.end(), "upstream/racing") == 1);
    std::string said;
    CHECK(CheckManifest("{\n\"format\": 1,\n\"game\" 2}", Library(), "2.0.0", "", &said).ends_with("line 3"));
    CHECK(CheckManifest(std::string(kMaxManifest + 1, ' '), Library(), "2.0.0", "", &said).find("128 KB") != std::string::npos);
}

// The whole way, as library.ps1 of the maintainers runs it: an Identity Provider's list and manifests over the network, put
// together with the game library, and the games named installed from files in a folder as if they were downloaded.
TEST_CASE("live library: from a running Identity Provider" * doctest::skip(!std::getenv("INFINITY_TEST_IDENTITY") || !std::getenv("INFINITY_TEST_SEAL_KEY"))) {
    const std::string identity = std::getenv("INFINITY_TEST_IDENTITY");
    const fs::path files = std::getenv("INFINITY_TEST_FILES");
    Launcher l("live-running");
    std::vector<std::string> errors;
    l.library = ReadPackFolder(std::getenv("INFINITY_TEST_LIBRARY"), &errors);
    REQUIRE(errors.empty());
    ApprovedMods mods([&] { return FetchApproved(identity); }, l.root / "approved-mods.json", {std::getenv("INFINITY_TEST_SEAL_KEY")},
                      [&](const std::string &app, const std::string &sha256) { return FetchApprovedManifest(identity, app, sha256); }, "99.0.0");
    mods.Ask();
    mods.Wait(std::chrono::seconds(20));
    REQUIRE(mods.Snapshot().phase == update::AskPhase::Known);
    REQUIRE(mods.Snapshot().apps);
    l.apps = *mods.Snapshot().apps;
    l.Compose();
    for (const auto &[app, why] : l.live->left_out) std::printf("left out %s: %s\n", app.c_str(), why.c_str());
    for (const auto &[game, options] : l.live->options)
        for (const ModOption &o : options) std::printf("%s: %s of %s%s\n", game.c_str(), o.name.c_str(), o.authors.c_str(), o.in_use ? " *" : "");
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
        l.SetUp(game.c_str());
        CHECK(l.Now(game.c_str()).ReadyToPlay());
        std::printf("installed %s %s\n", game.c_str(), l.Now(game.c_str()).facts.version.c_str());
    }
}
