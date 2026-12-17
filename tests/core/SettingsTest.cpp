// The settings file and the battery and network readers' Linux files.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "core/settings/Settings.h"
#include "core/system/SystemStatus.h"

namespace fs = std::filesystem;
using namespace infinity::core;

namespace {

fs::path Scratch(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Put(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

} // namespace

TEST_CASE("settings: each key kept beside the others, escaped, and taken away when emptied") {
    const fs::path file = Scratch("settings") / "settings.json";
    {
        settings::JsonSettingsFile s(file);
        CHECK(s.Get("language").empty());
        s.Set("language", "pt-BR");
        s.Set("ui_scale", "80");
        s.Set("identity", "https://id.example/\"x\"\\");
    }
    settings::JsonSettingsFile again(file);
    CHECK(again.Get("language") == "pt-BR");
    CHECK(again.Get("ui_scale") == "80");
    CHECK(again.Get("identity") == "https://id.example/\"x\"\\");
    again.Set("ui_scale", "");
    CHECK(settings::JsonSettingsFile(file).Get("ui_scale").empty());
    CHECK(settings::JsonSettingsFile(file).Get("language") == "pt-BR");
    CHECK(settings::JsonSettingsFile::Write({}) == "{}\n");
}

TEST_CASE("settings: the file from before (the language alone) still reads") {
    const fs::path file = Scratch("settings-old") / "settings.json";
    Put(file, "{\n  \"language\": \"ja\"\n}\n");
    CHECK(settings::JsonSettingsFile(file).Get("language") == "ja");
}

TEST_CASE("device: the machine's battery, not a controller's; the charger") {
    const fs::path root = Scratch("power");
    Put(root / "hidpp_battery_0/type", "Battery\n");
    Put(root / "hidpp_battery_0/scope", "Device\n");
    Put(root / "hidpp_battery_0/capacity", "5\n");
    CHECK_FALSE(system::ReadLinuxBattery(root.string())); // a mouse's only: a desktop

    Put(root / "BAT1/type", "Battery\n");
    Put(root / "BAT1/capacity", "87\n");
    Put(root / "BAT1/status", "Discharging\n");
    auto b = system::ReadLinuxBattery(root.string());
    REQUIRE(b);
    CHECK(b->percent == 87);
    CHECK(b->source == system::BatteryStatus::Source::OnBattery);

    Put(root / "ACAD/type", "Mains\n");
    Put(root / "ACAD/online", "1\n");
    Put(root / "BAT1/status", "Charging\n");
    CHECK(system::ReadLinuxBattery(root.string())->source == system::BatteryStatus::Source::Charging);
    Put(root / "BAT1/status", "Full\n");
    CHECK(system::ReadLinuxBattery(root.string())->source == system::BatteryStatus::Source::PluggedIn);
}

TEST_CASE("device: Wi-Fi's bars from its link quality, else a wired link that is up") {
    const fs::path root = Scratch("net");
    const fs::path wireless = root / "wireless", net = root / "net";
    Put(wireless, "Inter-| sta-|   Quality        |   Discarded packets\n"
                  " face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | 22\n"
                  " wlan0: 0000   52.  -58.  -256        0      0      0      0     12        0\n");
    auto n = system::ReadLinuxNetwork(wireless.string(), net.string());
    CHECK(n.kind == system::NetworkStatus::Kind::Wifi);
    CHECK(n.bars == 3); // 52 / 70: 74%

    Put(wireless, "Inter-| sta-|\n face | tus |\n");
    Put(net / "lo/operstate", "unknown\n");
    Put(net / "docker0/operstate", "up\n"); // no device: a bridge
    CHECK(system::ReadLinuxNetwork(wireless.string(), net.string()).kind == system::NetworkStatus::Kind::Offline);
    Put(net / "enp3s0/operstate", "up\n");
    Put(net / "enp3s0/device/vendor", "0x8086\n");
    CHECK(system::ReadLinuxNetwork(wireless.string(), net.string()).kind == system::NetworkStatus::Kind::Wired);

    CHECK(system::QualityBars(20) == 1);
    CHECK(system::WindowsBars(5) == 3);
    CHECK(system::WindowsBars(0) == 0);
}

// This machine's battery and network: run by hand (infinity_tests -tc="*this machine*" --no-skip); prints them.
TEST_CASE("device: this machine's battery and network" * doctest::skip()) {
    const auto b = system::ReadBattery();
    MESSAGE("battery: " << (b ? std::to_string(b->percent) + "% source " + std::to_string(static_cast<int>(b->source)) : std::string("none")));
    const auto n = system::ReadNetwork();
    MESSAGE("network: kind " << static_cast<int>(n.kind) << " bars " << n.bars);
}