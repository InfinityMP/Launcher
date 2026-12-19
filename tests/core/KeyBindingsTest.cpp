#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameSettings.h"
#include "core/games/KeyBindings.h"
#include "ui/host/InputNames.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;
using Names = std::vector<std::string>;

namespace {

constexpr PadLayout kNintendo = PadLayout::EastAccepts, kXbox = PadLayout::SouthAccepts;

const GameDescriptor &Mkw() {
    static const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    return *catalog.Find("mkw");
}

std::string ReadAll(const fs::path &f) {
    std::ifstream in(f, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("bindings: MKW's actions are in its options, with names the recomp knows") {
    const RecompManifest &m = Mkw().manifest;
    int actions = 0;
    for (const ManifestSetting &s : m.settings) {
        if (!s.bind) continue;
        INFO(s.id);
        ++actions;
        CHECK(s.group == "Key bindings");
        CHECK(s.bind->key == "input/" + s.id);
        CHECK_FALSE(s.help.empty());
        CHECK(s.bind->pad == s.bind->stick.empty()); // a stick's direction takes no button
        for (const auto &k : s.bind->keys) CHECK(IsKeyName(k));
        for (const auto &k : s.bind->refuses) CHECK(IsKeyName(k));
        for (const auto &layout : s.bind->pads)
            for (const auto &p : layout) CHECK(IsPadName(p));
    }
    CHECK(actions == 27);
    CHECK(m.pad_layout_key == "input/pad_layout");
    CHECK(Mkw().manifest_json.find("bind_a") == std::string::npos); // Recomp Launcher reads that file too
}

TEST_CASE("bindings: every key the launcher captures has a name the recomp reads, and back") {
    int named = 0;
    for (int code = 0; code < SDL_SCANCODE_COUNT; ++code) {
        const std::string name = infinity::ui::KeyName(static_cast<SDL_Scancode>(code));
        if (name.empty()) continue;
        INFO(name);
        ++named;
        CHECK(IsKeyName(name));
        CHECK(infinity::ui::KeyByName(name) == code);
    }
    CHECK(named == 26 + 10 + 10 + 44); // letters, digits, the number pad's digits, the named ones
    for (int b = SDL_BUTTON_LEFT; b <= SDL_BUTTON_X2; ++b) CHECK(IsKeyName(infinity::ui::MouseName(b)));
    for (const char *own : {"f1", "f8", "f10", "f11", "esc", ""}) CHECK_FALSE(IsKeyName(own)); // the recomp's own
}

TEST_CASE("bindings: a key moves from the action that had it; a line only for what differs from the defaults") {
    KeyBindings b(Mkw().manifest);
    CHECK(b.Keys("bind_a") == Names{"space", "enter", "e"});
    CHECK(b.Line("bind_a").empty());
    CHECK(b.SetKey("bind_x", 1, "e") == "bind_a");
    CHECK(b.Line("bind_a") == "key:space, key:enter, pad:default");
    CHECK(b.Line("bind_x") == "key:v, key:e, pad:default");
    CHECK(b.SetKey("bind_a", 1, "e") == "bind_x"); // in Enter's place
    CHECK(b.Keys("bind_a") == Names{"space", "e"});
    CHECK(b.Line("bind_x").empty());
    CHECK(b.SetKey("bind_a", 2, "enter").empty());
    CHECK(b.Line("bind_a").empty()); // the same keys in another order
    CHECK(b.SetKey("bind_lstick_up", 0, "").empty());
    CHECK(b.Line("bind_lstick_up") == "none"); // a stick's direction has no controller part
    CHECK(b.SetKey("bind_mute", 0, "mouse_l").empty()); // one it cannot have
    CHECK(b.Line("bind_mute").empty());
    CHECK(b.Keys("bind_y") == Names{"mouse_l"});
    CHECK(b.SetKey("bind_x", 0, "f1").empty()); // not a key of the game's
    CHECK(b.Keys("bind_x") == Names{"v"});
    b.Reset();
    CHECK(b.Line("bind_lstick_up").empty());
}

TEST_CASE("bindings: a controller button is swapped, then the same in both layouts until all are back") {
    KeyBindings b(Mkw().manifest);
    CHECK(b.Pads("bind_a", kNintendo) == Names{"east"});
    CHECK(b.Pads("bind_a", kXbox) == Names{"south"});
    CHECK(b.SetPad("bind_a", kXbox, "zr") == "bind_zr");
    CHECK(b.Line("bind_a") == "key:default, pad:zr");
    CHECK(b.Line("bind_zr") == "key:default, pad:south");
    CHECK(b.Line("bind_b") == "key:default, pad:east"); // the layout no longer moves it
    CHECK(b.Line("bind_l").empty());
    CHECK(b.Pads("bind_b", kNintendo) == Names{"east"});
    CHECK(b.SetPad("bind_a", kXbox, "south") == "bind_zr");
    for (const ManifestSetting &s : Mkw().manifest.settings)
        if (s.bind) CHECK(b.Line(s.id).empty());
    CHECK(b.Pads("bind_a", kNintendo) == Names{"east"});
    CHECK(b.SetPad("bind_lstick_up", kXbox, "l").empty()); // a stick stays a stick
    CHECK(b.Pads("bind_l", kXbox) == Names{"l"});
    CHECK(b.SetPad("bind_shake", kXbox, "").empty());
    CHECK(b.Line("bind_shake").empty());
}

TEST_CASE("bindings: a line is read as the recomp reads it") {
    KeyBindings b(Mkw().manifest);
    b.Read("bind_a", " KEY:Space , pad:ZR,key:nonsense");
    CHECK(b.Keys("bind_a") == Names{"space"});
    CHECK(b.Pads("bind_a", kNintendo) == Names{"zr"});
    b.Read("bind_b", "key:default, key:h"); // the part not named has nothing
    CHECK(b.Keys("bind_b") == Names{"lshift", "backspace", "h"});
    CHECK(b.Pads("bind_b", kXbox).empty());
    b.Read("bind_x", "key:nonsense"); // nothing valid: the defaults
    CHECK(b.Line("bind_x").empty());
    b.Read("bind_y", "none");
    CHECK(b.Line("bind_y") == "none");
    b.Read("bind_l", "pad:l");
    CHECK(b.Line("bind_l") == "pad:default");
}

TEST_CASE("bindings: the settings file gets the lines of what changed, the rest stays as it was") {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "bindings-mkw";
    fs::remove_all(dir);
    fs::create_directories(dir / "recompdata");
    const fs::path file = dir / "recompdata" / "mkw.ini";
    std::ofstream(file, std::ios::binary) << "[input]\npad_layout = nintendo\nbind_l = key:T,pad:l\n";
    const InstallFacts facts = InspectInstall(Mkw(), dir);
    std::string error;
    auto settings = GameSettings::Load(facts, &error);
    REQUIRE_MESSAGE(settings, error);
    CHECK(settings->LayoutInUse(kXbox) == kNintendo); // the setting's, not the controller's
    CHECK(settings->Bindings().Keys("bind_l") == Names{"t"});

    CHECK(settings->BindKey("bind_r", 0, "y").empty());
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(file) == "[input]\npad_layout = nintendo\nbind_l = key:T,pad:l\nbind_r = key:y, pad:default\n");
    for (const SettingView &v : settings->Views())
        if (v.setting->bind) CHECK(v.changed == (v.setting->id == "bind_l" || v.setting->id == "bind_r"));

    settings->ResetBindings();
    REQUIRE(settings->Save(&error));
    CHECK(ReadAll(file) == "[input]\npad_layout = nintendo\n");
    fs::remove_all(dir);
}