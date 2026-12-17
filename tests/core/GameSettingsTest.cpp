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
    CHECK(text == "# mine\r\nresolution = 1080\r\nunknown = keep\r\nfullscreen = 1\r\n");

    settings->Reset("resolution");
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(dir / "recompdata" / "mkw.ini").find("resolution = original") != std::string::npos);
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
        CHECK(groups[0].name == "Display");
        CHECK(groups[0].icon == "monitor");
        for (const SettingView &v : settings->Views()) {
            CAPTURE(v.setting->id);
            CHECK(std::any_of(groups.begin(), groups.end(), [&](const ManifestGroup &g) { return g.name == v.setting->group; }));
        }
    }
    auto mtf = GameSettings::Load(InspectInstall(*catalog.Find("mtf"), Fresh("settings-groups-mtf")), nullptr);
    std::vector<std::string> names;
    for (const ManifestGroup &g : mtf->Groups()) names.push_back(g.name);
    CHECK(names == std::vector<std::string>{"Display", "Graphics", "Audio", "Controls", "Language", "Unlocks"});
}
