#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/games/PlayPreparation.h"
#include "core/online/ServerChoice.h"
#include "core/platform/Candidate.h"
#include "core/settings/Ini.h"
#include "ui/pages/PrivacyPage.h"

using namespace infinity::core;
namespace fs = std::filesystem;

TEST_CASE("ini: a key set, kept, added in its section or removed; everything else as it was") {
    const std::string text = "# MKW\r\n[ui]\r\nui_theme = dark\r\n\r\n[display]\r\nwidth=1280\r\n";
    using settings::IniChange;
    CHECK(settings::EditIni(text, {{"ui", "shell", "native", true}}) == "# MKW\n[ui]\nui_theme = dark\nshell=native\n\n[display]\nwidth=1280\n");
    CHECK(settings::EditIni("[ui]\nshell = classic\n", {{"ui", "shell", "native", true}}) == "[ui]\nshell = classic\n"); // the player's
    CHECK(settings::EditIni("[ui]\nshell =\n", {{"ui", "shell", "native", true}}) == "[ui]\nshell =\n");
    CHECK(settings::EditIni("", {{"ui", "shell", "native", true}}) == "[ui]\nshell=native\n");
    CHECK(settings::EditIni("pin=1\nserver=http://old\n", {{"", "server", "https://new", false}, {"", "beholder", "", false}, {"", "identity", "https://id", false}}) ==
          "pin=1\nserver=https://new\nidentity=https://id\n");
    CHECK(settings::EditIni("server=a\nbeholder=b\nserver=c\n", {{"", "server", "d", false}, {"", "beholder", "", false}}) == "server=d\n");
    CHECK(settings::IniValue("[ui]\n shell = native \n", "shell") == "native");
    CHECK_FALSE(settings::IniValue("# shell = native\n", "shell"));
}

TEST_CASE("servers: the Beholder's listings read; the automatic pick is the official one") {
    const auto list = online::ParseListings(R"({"items":[
        {"endpoint":"http://kart.example:7000","name":"Community server","identity":"https://id.anarqz.dev","players":3,"capacity":50,"meta":{"queued":1,"lobbyPort":39421}},
        {"endpoint":"https://mkwrecompmp.anarqz.dev","name":"Infinity Official","official":true,"identity":"https://id.anarqz.dev","region":"sa-east"},
        {"endpoint":"https://bad.example/path","name":"x"},
        {"endpoint":"ftp://bad.example","name":"y"}]})");
    REQUIRE(list.size() == 2);
    CHECK(list[0].players == 3);
    CHECK(list[0].queued == 1);
    CHECK((list[0].lobby_port == 39421 && list[1].lobby_port == 0));
    CHECK(list[1].official);
    CHECK(online::AutomaticServer(list) == &list[1]);
    CHECK(online::AutomaticServer({}) == nullptr);
    CHECK(online::ParseRecordsServer(R"({"kind":"room","items":[],"records":"https://records.example"})") == "https://records.example");
    CHECK_FALSE(online::ParseRecordsServer(R"({"items":[],"records":"http://records.example"})"));
    CHECK_FALSE(online::ParseRecordsServer(R"({"items":[],"records":"https://records.example/x?y"})"));
    CHECK_FALSE(online::ParseRecordsServer(R"({"items":[]})")); // it does not say
    CHECK(online::ParseRecordsServer(R"({"items":[],"records":""})") == ""); // it has none
}

namespace {

std::string ReadAll(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

struct FakeDirectory final : online::IServerDirectory {
    std::vector<online::ServerListing> list;
    std::vector<online::ServerListing> Servers(const std::string &) override { return list; }
    uint64_t Revision() const override { return 0; }
};
struct FakeEndpoints final : online::IEndpoints {
    std::string identity = "https://id.anarqz.dev", beholder = "https://beholder.anarqz.dev";
    std::string Identity() const override { return identity; }
    std::string Beholder() const override { return beholder; }
    bool SetIdentity(std::string_view) override { return true; }
    bool SetBeholder(std::string_view) override { return true; }
};
struct FakeChoice final : online::IServerChoice {
    std::string chosen;
    std::string Chosen(const std::string &) const override { return chosen; }
    void Choose(const std::string &, const std::string &a) override { chosen = a; }
    Known last;
    Known LastKnown(const std::string &) const override { return last; }
    void Remember(const std::string &, const Known &server) override { last = server; }
};
struct FakeAccounts final : identity::IAccountStore {
    std::map<std::string, identity::Account> kept; // by origin
    std::string signed_out;
    Read Load(const std::string &origin, identity::Account *out) override {
        const auto it = kept.find(origin);
        *out = it == kept.end() ? identity::Account{} : it->second;
        out->signed_out = it == kept.end() ? signed_out : "";
        return it == kept.end() ? Read::None : Read::Found;
    }
    bool Save(const std::string &origin, const identity::Account &a) override { return kept[origin] = a, true; }
    bool Remove(const std::string &origin, const std::string &) override { return kept.erase(origin) > 0; }
};

void WriteAll(const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

// A game with a mod of its own accounts, on one server listed with Infinity's provider.
struct ModGame {
    FakeDirectory dir;
    FakeEndpoints endpoints;
    FakeChoice choice;
    FakeAccounts accounts;
    online::PlayerOnlineChoice online{choice, dir, endpoints};
    games::ModSettingsPreparation prepare{online, accounts};
    games::GameDescriptor game;
    games::InstallFacts facts;
    fs::path ini;
    explicit ModGame(const char *folder) {
        dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://official.example","official":true,"identity":"https://id.infinitymp.dev"},
            {"endpoint":"https://own.example","name":"Own accounts"}]})");
        game.infinity.id = "mkw";
        game.infinity.server_game = "mkwmp";
        game.infinity.mod.emplace();
        game.infinity.mod->online = games::ModSpec::Online{"{install}/mod.ini"};
        facts.install = fs::temp_directory_path() / folder;
        facts.game = &game;
        fs::remove_all(facts.install);
        ini = facts.install / "mod.ini";
        accounts.kept["https://id.infinitymp.dev"] = {"Rafa", "d.key", true, true, "1", ""};
    }
    ~ModGame() { std::error_code ec; fs::remove_all(facts.install, ec); }
    std::string Play() { return prepare.BeforePlay(facts, {}), ReadAll(ini); }
    std::string Value(const char *key) { return settings::IniValue(ReadAll(ini), key).value_or("-"); }
};

} // namespace

TEST_CASE("servers: the last one known keeps its lobby's port, and an older launcher's note of another drops it") {
    struct Memory final : settings::ISettings {
        std::map<std::string, std::string, std::less<>> values;
        std::string Get(std::string_view key) const override {
            const auto it = values.find(key);
            return it == values.end() ? std::string() : it->second;
        }
        void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
    } settings;
    online::SettingsServerChoice choice(settings);
    FakeDirectory dir;
    dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://a.example","official":true,"identity":"https://id.infinitymp.dev","meta":{"lobbyPort":39421}}]})");
    FakeEndpoints endpoints;
    online::PlayerOnlineChoice online(choice, dir, endpoints);
    games::InfinityProfile game;
    game.id = "smash", game.server_game = "smashmp";
    CHECK(online.For(game).lobby_port == 39421);
    dir.list.clear(); // the launcher starts again, the list has not come yet
    CHECK((online.For(game).server == "https://a.example" && online.For(game).lobby_port == 39421));
    CHECK(settings.values["server_last.smash"] == "https://a.example https://id.infinitymp.dev"); // as every launcher reads it
    settings.values["server_last.smash"] = "https://b.example";
    CHECK((online.For(game).server == "https://b.example" && online.For(game).lobby_port == 0));
    choice.Remember("smash", {"https://b.example", "", 0});
    CHECK(settings.values["server_lobby.smash"] == "39421 https://a.example"); // nothing new to keep

    // somebody else's server, alone on the list: played on as in every game, but the sign-in that comes with a lobby is for one the player chose
    dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://c.example","identity":"https://id.infinitymp.dev","meta":{"lobbyPort":5}}]})");
    CHECK((online.For(game).server == "https://c.example" && online.For(game).listed && online.For(game).lobby_port == 0));
    choice.Choose("smash", "https://c.example");
    CHECK(online.For(game).lobby_port == 5);
    const std::string moved = R"({"items":[{"endpoint":"https://new.example","official":true,"identity":"https://id.infinitymp.dev","meta":{"lobbyPort":9}}]})";
    dir.list = online::ParseListings(moved); // theirs is away: still their choice
    CHECK((online.For(game).server == "https://c.example" && choice.Chosen("smash") == "https://c.example"));

    // Infinity's own, picked by hand, moves to another address: followed there, once the list says so
    dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://a.example","official":true,"identity":"https://id.infinitymp.dev","meta":{"lobbyPort":39421}}]})");
    choice.Choose("smash", "https://a.example");
    CHECK(online.For(game).lobby_port == 39421);
    dir.list.clear();
    CHECK((online.For(game).server == "https://a.example" && choice.Chosen("smash") == "https://a.example"));
    dir.list = online::ParseListings(moved);
    CHECK((online.For(game).server == "https://new.example" && online.For(game).lobby_port == 9 && choice.Chosen("smash").empty()));

    // picked in an older launcher, which kept only the address: Infinity's domains say whose it was
    choice.Choose("smash", "https://smash.infinitymp.dev");
    CHECK((online.For(game).server == "https://new.example" && choice.Chosen("smash").empty()));
    CHECK((online::OnInfinitysDomain("https://a.anarqz.dev") && !online::OnInfinitysDomain("https://a.infinitymp.dev.example.org")));
    CHECK((!online::OnInfinitysDomain("https://notinfinitymp.dev") && !online::OnInfinitysDomain("http://a.infinitymp.dev") && !online::OnInfinitysDomain("https://a.infinitymp.dev:7000")));
}

TEST_CASE("play: with no server listed, a release candidate's mod is still kept off the live network") {
    ModGame g("infinity-play-candidate");
    g.dir.list.clear();
    CHECK(g.Play() == "infinity.store=1\n"); // a finished launcher leaves the choice to the mod
    platform::UseCandidate(true);
    g.endpoints.identity = "https://id-v2.infinitymp.dev", g.endpoints.beholder = "https://beholder-v2.infinitymp.dev";
    g.Play();
    platform::UseCandidate(false);
    CHECK((g.Value("identity") == "https://id-v2.infinitymp.dev" && g.Value("beholder") == "https://beholder-v2.infinitymp.dev"));
    CHECK((g.Value("server") == "-" && g.Value("name") == "-")); // nor is the live account in it
}

TEST_CASE("play: the mod pointed at the chosen server and the shared account; the recomp's defaults where it has none") {
    FakeDirectory dir;
    dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://official.example","official":true,"identity":"https://id.anarqz.dev"},
        {"endpoint":"https://own.example","name":"Own accounts"}]})");
    FakeEndpoints endpoints;
    FakeChoice choice;
    online::PlayerOnlineChoice online(choice, dir, endpoints);

    games::GameDescriptor game;
    game.infinity.id = "mkw";
    game.infinity.server_game = "mkwmp";
    game.infinity.mod.emplace();
    game.infinity.mod->online = games::ModSpec::Online{"{data}/profile/mod-settings/mkwmp.ini"};
    game.infinity.setting_defaults.push_back({"{data}/mkw.ini", "ui", "shell", "native"});

    const fs::path install = fs::temp_directory_path() / "infinity-play-test";
    fs::remove_all(install);
    games::InstallFacts facts;
    facts.install = install;
    facts.game = &game;
    FakeAccounts accounts;
    games::ModSettingsPreparation prepare(online, accounts);
    games::LaunchContext context;

    prepare.BeforePlay(facts, context); // automatic: the official server, its provider
    const fs::path ini = install / "recompdata/profile/mod-settings/mkwmp.ini";
    CHECK(ReadAll(ini) == "server=https://official.example\nidentity=https://id.anarqz.dev\ninfinity.store=1\n");
    CHECK(ReadAll(install / "recompdata/mkw.ini") == "[ui]\nshell=native\n");

    choice.chosen = "https://own.example"; // a server with its own accounts: no provider
    endpoints.beholder = "https://beholder.community.example";
    prepare.BeforePlay(facts, context);
    CHECK(ReadAll(ini) == "server=https://own.example\ninfinity.store=1\nbeholder=https://beholder.community.example\n");

    context.with_mod = false; // offline: the mod's file untouched
    choice.chosen = "https://official.example";
    prepare.BeforePlay(facts, context);
    CHECK(ReadAll(ini).starts_with("server=https://own.example"));
    fs::remove_all(install);
}

TEST_CASE("privacy: the policy's Markdown as headings and paragraphs") {
    const auto blocks = infinity::ui::PolicyBlocks("# Privacy\n\nWe keep **your** gamertag\nand [Discord](https://x) id.\n\n- one\n- two `x`\n## End\n");
    REQUIRE(blocks.size() == 5);
    CHECK(blocks[0].heading);
    CHECK(blocks[0].text == "Privacy");
    CHECK(blocks[1].text == "We keep your gamertag and Discord id.");
    CHECK(blocks[2].text == "\xE2\x80\xA2 one");
    CHECK(blocks[3].text == "\xE2\x80\xA2 two x");
    CHECK(blocks[4].heading);
}
TEST_CASE("play: a mod started by its arguments is in the recomp's list when the recomp's own front end opens") {
    ModGame g("infinity-front-end-list");
    g.game.infinity.mod->id = "mkwmp";
    g.game.infinity.mod->launch_args = {"--mod", "mkwmp"};
    g.game.infinity.mods.emplace();
    g.game.infinity.mods->list.file = "{data}/mkw.ini";
    g.game.infinity.mods->list.section = "launcher";
    g.game.infinity.mods->list.key = "mods";
    const fs::path ini = g.facts.install / "recompdata/mkw.ini";
    WriteAll(ini, "[launcher]\nmods = skin\n");
    g.prepare.BeforePlay(g.facts, {});
    CHECK(ReadAll(ini) == "[launcher]\nmods = skin\n"); // Play names it itself
    games::LaunchContext context;
    context.front_end = true;
    g.prepare.BeforePlay(g.facts, context);
    CHECK(settings::IniValue(ReadAll(ini), "mods") == "skin,mkwmp");
    const std::string once = ReadAll(ini);
    g.prepare.BeforePlay(g.facts, context);
    CHECK(ReadAll(ini) == once);
}

TEST_CASE("play: a recomp online on its own gets the server picked, where it keeps its choice") {
    FakeDirectory dir;
    dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://deluxekartmp.example","official":true}]})");
    FakeEndpoints endpoints;
    FakeChoice choice;
    online::PlayerOnlineChoice online(choice, dir, endpoints);
    games::GameDescriptor game;
    game.infinity.id = "mk8";
    game.infinity.server_game = "deluxekartmp";
    game.infinity.server_file = "{data}/infinity-server.json";
    const fs::path install = fs::temp_directory_path() / "infinity-play-server-file";
    fs::remove_all(install);
    games::InstallFacts facts;
    facts.install = install;
    facts.game = &game;
    FakeAccounts accounts;
    games::ModSettingsPreparation prepare(online, accounts);
    prepare.BeforePlay(facts, games::LaunchContext{});
    CHECK(ReadAll(install / "recompdata/infinity-server.json") == "\"https://deluxekartmp.example\"");
    fs::remove_all(install);
}

TEST_CASE("play: the player's account is in the mod's settings, whole, before the game starts") {
    ModGame g("infinity-play-account");
    g.Play();
    CHECK(g.Value("pin_name") == "Rafa");
    CHECK(g.Value("pin") == "d.key");
    CHECK(g.Value("consent18") == "1");
    CHECK(g.Value("pin_discord") == "1");
    // another sign-in in the launcher: the next start is theirs
    g.accounts.kept["https://id.infinitymp.dev"] = {"Bia", "d.other", true, false, "", ""};
    g.Play();
    CHECK(g.Value("pin_name") == "Bia");
    CHECK(g.Value("consent18") == "0");
    // a name without its key is never written: a mod would register it
    g.accounts.kept["https://id.infinitymp.dev"].secret.clear();
    WriteAll(g.ini, "");
    g.Play();
    CHECK(g.Value("pin_name") == "-");
}

TEST_CASE("play: an account is never left for another origin's server, and a sign-out reaches the mod") {
    ModGame g("infinity-play-origin");
    g.Play();
    g.choice.chosen = "https://own.example"; // its own accounts, none kept there
    g.Play();
    CHECK(g.Value("server") == "https://own.example");
    CHECK(g.Value("pin") == "-");
    CHECK(g.Value("pin_name") == "-");
    // one made in the game, on that server, stays
    WriteAll(g.ini, "server=https://own.example\npin_name=Kart\npin=123456\n");
    g.Play();
    CHECK(g.Value("pin") == "123456");
    // settings that name no server were for Infinity's: nothing of them is left for another's
    WriteAll(g.ini, "pin_name=Rafa\npin=d.key\n");
    g.Play();
    CHECK(g.Value("pin") == "-");
    // signed out in the launcher
    g.choice.chosen.clear();
    g.Play();
    CHECK(g.Value("pin_name") == "Rafa");
    g.accounts.kept.clear();
    g.accounts.signed_out = "Rafa";
    g.Play();
    CHECK(g.Value("pin_name") == "-");
    CHECK(g.Value("pin") == "-");
}

TEST_CASE("play: while the directory has not answered, the server and its provider are the last known") {
    ModGame g("infinity-play-last");
    g.dir.list.clear();
    g.Play();
    CHECK(g.Value("server") == "-");
    g.dir.list = online::ParseListings(R"({"items":[{"endpoint":"https://official.example","official":true,"identity":"https://id.infinitymp.dev"}]})");
    g.Play();
    g.dir.list.clear();
    WriteAll(g.ini, "");
    g.Play();
    CHECK(g.Value("server") == "https://official.example");
    CHECK(g.Value("identity") == "https://id.infinitymp.dev");
    CHECK(g.Value("pin_name") == "Rafa");
}

TEST_CASE("play: in a Wine prefix the settings are the prefix's, and an old account does not come back from its copies") {
    ModGame g("infinity-play-prefix");
    g.game.infinity.mod->online->settings = "{appdata}/Game/mod.ini";
    g.facts.windows_appdata = g.facts.install / "pfx/drive_c/users/steamuser/AppData/Roaming";
    g.ini = g.facts.windows_appdata / "Game/mod.ini";
    const fs::path store = g.facts.windows_appdata / "Infinity/accounts.dat";
    const std::string other = "acct.bbbbbbbbbbbbbbbb.server=https://own.example\nacct.bbbbbbbbbbbbbbbb.name=Kart\nacct.bbbbbbbbbbbbbbbb.pin=123456\n";
    WriteAll(g.ini, "acct.list=aaaaaaaaaaaaaaaa,bbbbbbbbbbbbbbbb\nacct.aaaaaaaaaaaaaaaa.server=https://id.anarqz.dev#identity\n"
                    "acct.aaaaaaaaaaaaaaaa.name=Rafa\nacct.aaaaaaaaaaaaaaaa.pin=d.key\n" + other);
    WriteAll(store, "x");
    g.Play();
    CHECK(fs::exists(store)); // the same account: nothing to take away
    g.accounts.kept["https://id.infinitymp.dev"] = {"Bia", "d.other", true, true, "", ""};
    g.Play();
    CHECK_FALSE(fs::exists(store));
    CHECK(g.Value("acct.list") == "bbbbbbbbbbbbbbbb");
    CHECK(g.Value("acct.aaaaaaaaaaaaaaaa.pin") == "-");
    CHECK(g.Value("acct.bbbbbbbbbbbbbbbb.pin") == "123456");
    CHECK(g.Value("pin_name") == "Bia");
}

TEST_CASE("play: a mod that only shows a name gets the gamertag, never over the player's own") {
    ModGame g("infinity-play-name");
    g.game.infinity.mod->online = games::ModSpec::Online{"{install}/mod.ini", "", "", "beholder_url", "", "name", "", "", ""};
    CHECK(g.Play() == "name=Rafa\n");
    WriteAll(g.ini, "name=Samus\n");
    CHECK(g.Play() == "name=Samus\n");
}

TEST_CASE("play: a recomp with players of its own: the mod's settings are the one's it plays as") {
    ModGame g("infinity-play-players");
    g.game.infinity.player_folder = games::PlayerFolder{"{install}/mkw.ini", "player", "{install}/profile/players/{player}", "{install}/profile"};
    const auto settings = [&] { return g.facts.Places().Path("{player_folder}/mod.ini"); };
    CHECK(settings() == g.facts.Places().Path("{install}/profile/mod.ini"));
    WriteAll(g.facts.install / "mkw.ini", "[launcher]\nplayer = 2\n");
    CHECK(settings() == g.facts.Places().Path("{install}/profile/mod.ini")); // its folder is gone: the first plays
    fs::create_directories(g.facts.install / "profile/players/2");
    CHECK(settings() == g.facts.Places().Path("{install}/profile/players/2/mod.ini"));
    WriteAll(g.facts.install / "mkw.ini", "[launcher]\nplayer = ../2\n");
    CHECK(settings() == g.facts.Places().Path("{install}/profile/mod.ini"));
}

TEST_CASE("play: nothing is written into the folder of a mod that is not there, or a settings file alone would pass for it") {
    ModGame g("infinity-play-no-mod");
    g.game.infinity.mod->id = "racemp";
    g.game.infinity.mod->mods_dir = "{install}/mods";
    g.game.infinity.setting_defaults.push_back({"{install}/mods/racemp/settings.ini", "", "laps", "3"});
    g.game.infinity.setting_defaults.push_back({"{install}/game.ini", "", "shell", "native"});
    g.game.infinity.server_file = "{install}/mods/racemp/server.json";
    g.Play();
    CHECK_FALSE(fs::exists(g.facts.install / "mods" / "racemp"));
    CHECK(settings::IniValue(ReadAll(g.facts.install / "game.ini"), "shell").value_or("-") == "native");
    fs::create_directories(g.facts.install / "mods" / "racemp");
    g.facts.mod_installed = true;
    g.Play();
    CHECK(settings::IniValue(ReadAll(g.facts.install / "mods" / "racemp" / "settings.ini"), "laps").value_or("-") == "3");
}
