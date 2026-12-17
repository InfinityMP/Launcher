#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameSettings.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string ReadAll(const fs::path &f) {
    std::ifstream in(f, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

const SettingView *Find(const std::vector<SettingView> &views, const std::string &id) {
    for (const SettingView &v : views)
        if (v.setting->id == id) return &v;
    return nullptr;
}

} // namespace

TEST_CASE("settings: values come from the file, then the defaults; only changed keys are written") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("settings-mkw");
    fs::create_directories(dir / "recompdata");
    std::ofstream(dir / "recompdata" / "mkw.ini", std::ios::binary) << "# mine\r\nresolution = 1080\r\nunknown = keep\r\n";
    const InstallFacts facts = InspectInstall(*catalog.Find("mkw"), dir);

    std::string error;
    auto settings = GameSettings::Load(facts, &error);
    REQUIRE_MESSAGE(settings, error);
    auto views = settings->Views();
    const SettingView *res = Find(views, "resolution");
    REQUIRE(res);
    CHECK(res->setting->choices[static_cast<size_t>(res->choice)].label == "1080p");
    CHECK(res->changed);
    const SettingView *full = Find(views, "fullscreen");
    REQUIRE(full);
    CHECK(full->setting->choices[static_cast<size_t>(full->choice)].label == "Windowed"); // its default
    CHECK_FALSE(full->changed);

    settings->Choose("fullscreen", 1);
    CHECK(settings->Dirty());
    REQUIRE(settings->Save(&error));
    const std::string text = ReadAll(dir / "recompdata" / "mkw.ini");
    CHECK(text == "# mine\r\nresolution = 1080\r\nunknown = keep\r\n\r\n[display]\r\nfullscreen = 1\r\n"); // a new key in its section

    settings->Reset("resolution");
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(dir / "recompdata" / "mkw.ini").find("resolution = original") != std::string::npos);
}

TEST_CASE("settings: a TOML config (GoldenEye's ge.toml) is read and written, the rest of it kept") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("settings-goldeneye");
    fs::create_directories(dir / "resources" / "userdata");
    const fs::path file = dir / "resources" / "userdata" / "ge.toml";
    std::ofstream(file, std::ios::binary) << "# GoldenEye 007 PC settings.\nfullscreen = true\ngpu_plugin = \"xenos\"\nmods = \"spyagentmp\"\n";
    const InstallFacts facts = InspectInstall(*catalog.Find("goldeneye"), dir);

    std::string error;
    auto settings = GameSettings::Load(facts, &error);
    REQUIRE_MESSAGE(settings, error);
    auto views = settings->Views();
    const SettingView *full = Find(views, "fullscreen");
    REQUIRE(full);
    CHECK(full->setting->choices[static_cast<size_t>(full->choice)].label == "Fullscreen");
    const SettingView *sens = Find(views, "mouse_sens");
    REQUIRE(sens);
    CHECK(sens->number == doctest::Approx(1.0)); // its default

    settings->Choose("fullscreen", 0);
    settings->Slide("mouse_sens", 2.5);
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(file) == "# GoldenEye 007 PC settings.\nfullscreen = false\ngpu_plugin = \"xenos\"\nmods = \"spyagentmp\"\nge_mouse_sens = 2.50\n");
    auto again = GameSettings::Load(facts, &error);
    REQUIRE(again);
    CHECK(Find(again->Views(), "mouse_sens")->number == doctest::Approx(2.5));
}

TEST_CASE("settings: a value set in the game's own menu matches no choice and is left alone") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("settings-custom");
    fs::create_directories(dir / "recompdata");
    std::ofstream(dir / "recompdata" / "mkw.ini") << "resolution = 1234\n";
    auto settings = GameSettings::Load(InspectInstall(*catalog.Find("mkw"), dir), nullptr);
    REQUIRE(settings);
    CHECK(Find(settings->Views(), "resolution")->choice == -1);
    CHECK_FALSE(settings->Dirty());
}

TEST_CASE("settings: a new file starts from the manifest's \"new\" values, as Recomp Launcher makes it") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("settings-mtf");
    const InstallFacts facts = InspectInstall(*catalog.Find("mtf"), dir);
    REQUIRE(ApplyConfigRules(facts, nullptr));
    const std::string text = ReadAll(dir / "mtf.ini");
    CHECK(text.find("GRAPHICS_PRESET = recommended") != std::string::npos);
    CHECK(text.find("LANG = en-US") != std::string::npos);
    // a second time changes nothing
    REQUIRE(ApplyConfigRules(facts, nullptr));
    CHECK(ReadAll(dir / "mtf.ini") == text);
}

TEST_CASE("settings: Section/Key splits") {
    CHECK(SplitKey("Graphics/Width") == std::pair<std::string, std::string>{"Graphics", "Width"});
    CHECK(SplitKey("Width") == std::pair<std::string, std::string>{"", "Width"});
}

TEST_CASE("settings: categories come in the manifest's order, each with its icon, and every setting is in one") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const char *id : {"mkw", "mtf", "starfox"}) {
        CAPTURE(id);
        auto settings = GameSettings::Load(InspectInstall(*catalog.Find(id), Fresh((std::string("settings-groups-") + id).c_str())), nullptr);
        REQUIRE(settings);
        const std::vector<ManifestGroup> groups = settings->Groups();
        REQUIRE(groups.size() >= 2);
        CHECK_FALSE(groups[0].name.empty());
        CHECK_FALSE(groups[0].icon.empty());
        for (const SettingView &v : settings->Views()) {
            CAPTURE(v.setting->id);
            CHECK(std::any_of(groups.begin(), groups.end(), [&](const ManifestGroup &g) { return g.name == v.setting->group; }));
        }
    }
    auto mtf = GameSettings::Load(InspectInstall(*catalog.Find("mtf"), Fresh("settings-groups-mtf")), nullptr);
    std::vector<std::string> names;
    for (const ManifestGroup &g : mtf->Groups()) names.push_back(g.name);
    CHECK(names == std::vector<std::string>{"Screen", "Graphics", "Game", "Sound", "Controls", "Multiplayer", "Cheats", "Menu", "Advanced"}); // its overlay's tabs
}

TEST_CASE("settings: a folder's own manifest (fewer settings, no categories) shows Infinity's settings in their categories") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("settings-adopt-groups");
    std::string manifest = catalog.Find("mtf")->manifest_json;
    const size_t groups = manifest.find("\"groups\""); // upstream's: no categories
    REQUIRE(groups != std::string::npos);
    manifest.erase(groups, manifest.find("\"settings\"", groups) - groups);
    for (size_t at = manifest.find("\"group\": "); at != std::string::npos; at = manifest.find("\"group\": "))
        manifest.erase(at, manifest.find('\n', at) - at + 1);
    const size_t first = manifest.find("\"id\": \"volume\""); // a setting upstream's list does not have
    REQUIRE(first != std::string::npos);
    manifest.replace(first, 14, "\"id\": \"upstream_volume\"");
    std::ofstream(dir / "recomplauncher.json", std::ios::binary) << manifest;
    const InstallFacts facts = InspectInstall(*catalog.Find("mtf"), dir); // the settings read its manifest: kept alive
    REQUIRE(facts.manifest);
    auto settings = GameSettings::Load(facts, nullptr);
    REQUIRE(settings);
    REQUIRE(settings->Groups().size() == 9);
    CHECK(settings->Groups()[0].name == "Screen");
    REQUIRE(Find(settings->Views(), "volume"));
    CHECK(Find(settings->Views(), "volume")->setting->group == "Sound");
    CHECK_FALSE(Find(settings->Views(), "upstream_volume"));
    CHECK(facts.manifest->start.program == catalog.Find("mtf")->manifest.start.program); // the rest stays the folder's
}

TEST_CASE("settings: categories keep to Recomp Launcher's schema (an id), their icons are Infinity's") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const GameDescriptor &game : catalog.All()) {
        CAPTURE(game.infinity.id);
        CHECK(game.manifest_json.find("\"icon\"") == std::string::npos); // not a key of the schema's groups
        for (const ManifestGroup &g : game.manifest.groups) {
            CHECK_FALSE(g.name.empty());
            CHECK_FALSE(g.icon.empty());
        }
    }
    // a copy Infinity wrote before ("name" and "icon") still reads
    const auto old = ParseRecompManifest(R"({"format":1,"repo":"a/b","start":{"program":["x.exe"]},
        "groups":[{"name":"Display","icon":"monitor"}]})", nullptr);
    REQUIRE(old);
    REQUIRE(old->groups.size() == 1);
    CHECK(old->groups[0].name == "Display");
    CHECK(old->groups[0].icon == "monitor");
}
