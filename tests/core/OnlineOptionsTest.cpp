#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameSettings.h"
#include "ui/media/MediaDevices.h"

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

const std::string kProfile = R"({ "id": "x", "name": "X", "repo": "a/x",
  "online_options": {
    "config": [ { "id": "mod", "format": "ini", "file": "{data}/mod.ini" } ],
    "groups": [ { "id": "online.group.voice", "icon": "mic" } ],
    "settings": [
      { "id": "mic", "in": "mod", "group": "online.group.voice", "label": "online.microphone",
        "device": { "kind": "microphone", "key": "voice_input", "volume": "voice_in_gain" } },
      { "id": "nokey", "in": "mod", "device": { "kind": "camera" } }
    ] } })";

} // namespace

TEST_CASE("online options: infinity.json's online_options is read as a manifest's options, devices included") {
    std::string error;
    const auto profile = ParseInfinityProfile(kProfile, &error);
    REQUIRE_MESSAGE(profile, error);
    REQUIRE(profile->online_options);
    const RecompManifest &o = *profile->online_options;
    REQUIRE(o.config.size() == 1);
    CHECK(o.config[0].id == "mod");
    CHECK(o.config[0].files == std::vector<std::string>{"{data}/mod.ini"});
    REQUIRE(o.groups.size() == 1);
    CHECK(o.groups[0].icon == "mic");
    REQUIRE(o.settings.size() == 2);
    REQUIRE(o.settings[0].device);
    CHECK(o.settings[0].device->kind == "microphone");
    CHECK(o.settings[0].device->key == "voice_input");
    CHECK(o.settings[0].device->volume == "voice_in_gain");
    CHECK_FALSE(o.settings[1].device); // a device needs its key

    const auto none = ParseInfinityProfile(R"({ "id": "x", "name": "X", "repo": "a/x", "online_options": { "settings": [] } })", &error);
    REQUIRE(none);
    CHECK_FALSE(none->online_options); // nothing to show: no button
}

TEST_CASE("online options: Mario Kart World's are MKWMP's voice, camera and anti-cheat keys, with its defaults") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor *mkw = catalog.Find("mkw");
    REQUIRE(mkw);
    REQUIRE(mkw->infinity.online_options);
    const fs::path dir = Fresh("online-options-mkw");
    const fs::path ini = dir / "recompdata" / "profile" / "mod-settings" / "mkwmp.ini";
    fs::create_directories(ini.parent_path());
    std::ofstream(ini, std::ios::binary) << "identity=abc\nserver=eu\nvoice_input={0.0.1.00000000}.{old}\n";
    const InstallFacts facts = InspectInstall(*mkw, dir);

    std::string error;
    auto settings = GameSettings::Load(*mkw->infinity.online_options, facts.Places(), {}, &error);
    REQUIRE_MESSAGE(settings, error);
    auto views = settings->Views();
    const SettingView *voice = Find(views, "voice");
    REQUIRE(voice);
    CHECK(voice->setting->choices[static_cast<size_t>(voice->choice)].label == "On"); // MKWMP: voice on unless set off
    const SettingView *input = Find(views, "voice_input");
    REQUIRE(input);
    CHECK(input->enabled);
    CHECK(input->raw == "{0.0.1.00000000}.{old}");
    const SettingView *gain = Find(views, "voice_in_gain");
    REQUIRE(gain);
    CHECK(gain->number == 100);
    const SettingView *mine = Find(views, "camera");
    REQUIRE(mine);
    CHECK_FALSE(mine->enabled); // the camera is off: "Show my camera" waits for it
    const SettingView *anticheat = Find(views, "anticheat_realtime");
    REQUIRE(anticheat);
    CHECK(anticheat->setting->choices[static_cast<size_t>(anticheat->choice)].label == "On");
    CHECK(settings->KeyValue("voice_out_gain") == "100");

    settings->Choose("camera_view", 1);
    settings->Slide("voice_in_gain", 40);
    settings->PickDevice("voice_output", "{0.0.0.00000000}.{speakers}");
    settings->PickDevice("voice_input", ""); // the system's default: no key, as MKWMP writes it
    settings->PickDevice("camera_device", "Integrated Camera (2)");
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(ini) == "identity=abc\nserver=eu\ncamera_view = 1\nvoice_in_gain = 40\nvoice_output = {0.0.0.00000000}.{speakers}\n"
                         "camera_device = Integrated Camera (2)\n"); // the launcher's own keys kept

    settings = GameSettings::Load(*mkw->infinity.online_options, facts.Places(), {}, &error);
    REQUIRE(settings);
    views = settings->Views();
    CHECK(Find(views, "camera")->enabled);
    CHECK(Find(views, "camera_view")->setting->choices[static_cast<size_t>(Find(views, "camera_view")->choice)].label == "On");
    CHECK(Find(views, "voice_input")->raw.empty());
    CHECK(Find(views, "voice_output")->raw == "{0.0.0.00000000}.{speakers}");

    settings->Choose("voice", 0); // voice off: its devices and volumes wait for it
    views = settings->Views();
    CHECK_FALSE(Find(views, "voice_input")->enabled);
    CHECK_FALSE(Find(views, "voice_in_gain")->enabled);
}

TEST_CASE("online options: devices known by name get MKWMP's ids, a second of a name \" (2)\"") {
    using infinity::ui::media::NamesAsIds;
    CHECK(NamesAsIds({"Cam", "OBS Virtual Camera", "Cam", "Cam"}) ==
          std::vector<std::string>{"Cam", "OBS Virtual Camera", "Cam (2)", "Cam (3)"});
    CHECK(NamesAsIds({"Cam (2)", "Cam", "Cam"}) == std::vector<std::string>{"Cam (2)", "Cam", "Cam (3)"});
}
