#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/games/PlayPreparation.h"
#include "core/online/ServerChoice.h"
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
        {"endpoint":"http://kart.example:7000","name":"Community server","identity":"https://id.anarqz.dev","players":3,"capacity":50,"meta":{"queued":1}},
        {"endpoint":"https://mkwrecompmp.anarqz.dev","name":"Infinity Official","official":true,"identity":"https://id.anarqz.dev","region":"sa-east"},
        {"endpoint":"https://bad.example/path","name":"x"},
        {"endpoint":"ftp://bad.example","name":"y"}]})");
    REQUIRE(list.size() == 2);
    CHECK(list[0].players == 3);
    CHECK(list[0].queued == 1);
    CHECK(list[1].official);
    CHECK(online::AutomaticServer(list) == &list[1]);
    CHECK(online::AutomaticServer({}) == nullptr);
}

namespace {

struct FakeDirectory final : online::IServerDirectory {
    std::vector<online::ServerListing> list;
    std::vector<online::ServerListing> Servers(const std::string &) override { return list; }
    uint64_t Revision() const override { return 0; }
};
struct FakeEndpoints final : online::IEndpoints {
    std::string beholder = "https://beholder.anarqz.dev";
    std::string Identity() const override { return "https://id.anarqz.dev"; }
    std::string Beholder() const override { return beholder; }
    bool SetIdentity(std::string_view) override { return true; }
    bool SetBeholder(std::string_view) override { return true; }
};
struct FakeChoice final : online::IServerChoice {
    std::string chosen;
    std::string Chosen(const std::string &) const override { return chosen; }
    void Choose(const std::string &, const std::string &a) override { chosen = a; }
};

std::string ReadAll(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

} // namespace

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
    games::ModSettingsPreparation prepare(online);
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
    games::ModSettingsPreparation prepare(online);
    prepare.BeforePlay(facts, games::LaunchContext{});
    CHECK(ReadAll(install / "recompdata/infinity-server.json") == "\"https://deluxekartmp.example\"");
    fs::remove_all(install);
}
