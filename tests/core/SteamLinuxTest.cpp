// What the launcher learned from MKWMP's and mkw-recomp's launchers about Linux, Steam and the AppImage: the children's
// environment, Steam's session and installs, programs without their execute bit, folders reached through links.
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/games/Uninstall.h"
#include "core/platform/ChildEnvironment.h"
#include "core/platform/Paths.h"
#include "core/platform/SteamSession.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/system/Runners.h"
#include "core/system/SteamInstalls.h"

#if !defined(_WIN32)
#include <cstdlib>
#endif

namespace fs = std::filesystem;
using namespace infinity::core;
using platform::ChildEnvironment;
using platform::ChildKind;
using platform::PackageFolders;

namespace {

using Env = std::vector<std::string>;

bool HasEntry(const Env &env, const std::string &entry) { return std::find(env.begin(), env.end(), entry) != env.end(); }

bool HasName(const Env &env, const std::string &name) {
    return std::any_of(env.begin(), env.end(), [&](const std::string &e) { return e.starts_with(name + "="); });
}

platform::EnvLookup Lookup(std::map<std::string, std::string> vars) {
    return [vars = std::move(vars)](const char *name) -> std::optional<std::string> {
        const auto it = vars.find(name);
        if (it == vars.end()) return std::nullopt;
        return it->second;
    };
}

const PackageFolders kAppImage{"/tmp/.mount_InfinXyz", {"/tmp/.mount_InfinXyz/usr/bin/lib"}};

// The environment of the launcher's AppImage started by Steam (Game Mode): the runtime's variables, an AppRun's
// folders first in the lists, Steam's runtime and overlay.
Env SteamAppImageEnv() {
    return {"HOME=/home/deck",
            "APPIMAGE=/home/deck/Applications/Infinity-Launcher-x86_64.AppImage",
            "APPDIR=/tmp/.mount_InfinXyz",
            "ARGV0=./Infinity-Launcher-x86_64.AppImage",
            "OWD=/home/deck",
            "LD_LIBRARY_PATH=/tmp/.mount_InfinXyz/usr/lib::/home/deck/.local/share/Steam/ubuntu12_32/steam-runtime/pinned_libs_64:/usr/lib/extra",
            "LD_PRELOAD=/home/deck/.local/share/Steam/ubuntu12_32/gameoverlayrenderer.so:/home/deck/.local/share/Steam/ubuntu12_64/gameoverlayrenderer.so",
            "PATH=/tmp/.mount_InfinXyz/usr/bin:/usr/local/bin:/usr/bin",
            "XDG_DATA_DIRS=/tmp/.mount_InfinXyz/usr/share:/usr/share",
            "PYTHONHOME=/tmp/.mount_InfinXyz/usr",
            "GSETTINGS_SCHEMA_DIR=/tmp/.mount_OtherAb/usr/share/glib-2.0/schemas",
            "SteamAppId=3489201234",
            "SteamGamepadUI=1",
            "WEIRD"};
}

} // namespace

TEST_CASE("child environment: a game gets none of the launcher's AppImage, and Steam's overlay and runtime stay") {
    const Env out = ChildEnvironment(SteamAppImageEnv(), kAppImage, ChildKind::Program);
    for (const char *name : {"APPIMAGE", "APPDIR", "ARGV0", "OWD", "PYTHONHOME", "GSETTINGS_SCHEMA_DIR"}) CHECK_FALSE(HasName(out, name));
    CHECK(HasEntry(out, "LD_LIBRARY_PATH=/home/deck/.local/share/Steam/ubuntu12_32/steam-runtime/pinned_libs_64:/usr/lib/extra"));
    CHECK(HasEntry(out, "LD_PRELOAD=/home/deck/.local/share/Steam/ubuntu12_32/gameoverlayrenderer.so:/home/deck/.local/share/Steam/ubuntu12_64/gameoverlayrenderer.so"));
    CHECK(HasEntry(out, "PATH=/usr/local/bin:/usr/bin"));
    CHECK(HasEntry(out, "XDG_DATA_DIRS=/usr/share"));
    CHECK(HasEntry(out, "HOME=/home/deck"));
    CHECK(HasEntry(out, "SteamAppId=3489201234"));
    CHECK(HasEntry(out, "WEIRD"));
}

TEST_CASE("child environment: a desktop program gets the session's libraries back, without Steam's overlay") {
    Env env = SteamAppImageEnv();
    Env out = ChildEnvironment(env, kAppImage, ChildKind::Desktop);
    CHECK_FALSE(HasName(out, "LD_PRELOAD"));
    CHECK(HasEntry(out, "LD_LIBRARY_PATH=/usr/lib/extra")); // Steam's runtime out too
    CHECK_FALSE(HasName(out, "APPIMAGE"));

    // the one Steam saved before its runtime, when it did
    env.push_back("SYSTEM_LD_LIBRARY_PATH=/opt/mine/lib");
    out = ChildEnvironment(env, kAppImage, ChildKind::Desktop);
    CHECK(HasEntry(out, "LD_LIBRARY_PATH=/opt/mine/lib"));
    env.back() = "SYSTEM_LD_LIBRARY_PATH=";
    out = ChildEnvironment(env, kAppImage, ChildKind::Desktop);
    CHECK_FALSE(HasName(out, "LD_LIBRARY_PATH"));
}

TEST_CASE("child environment: outside an AppImage nothing changes, and a list left empty goes") {
    const Env plain = {"HOME=/home/p", "PATH=/usr/bin:/bin", "LD_LIBRARY_PATH=/opt/a", "XDG_DATA_DIRS=/usr/share::/x"};
    CHECK(ChildEnvironment(plain, {}, ChildKind::Program) == plain);

    // an extracted AppImage (no mount): its APPDIR and the lib/ beside the program
    const PackageFolders extracted{"/home/p/Infinity/squashfs-root", {"/home/p/Infinity/squashfs-root/usr/bin/lib"}};
    const Env env = {"APPDIR=/home/p/Infinity/squashfs-root/", "LD_LIBRARY_PATH=/home/p/Infinity/squashfs-root/usr/bin/lib/",
                     "PATH=/home/p/Infinity/squashfs-root/usr/bin", "XDG_DATA_DIRS=/home/p/Infinity/squashfs-root-other/share"};
    const Env out = ChildEnvironment(env, extracted, ChildKind::Program);
    CHECK(out == Env{"XDG_DATA_DIRS=/home/p/Infinity/squashfs-root-other/share"});
}

TEST_CASE("Steam's session: started by Steam, its gamepad UI, gamescope, the Deck") {
    using platform::ReadSteamSession;
    const auto none = ReadSteamSession(Lookup({}));
    CHECK_FALSE(none.started_by_steam);
    CHECK_FALSE(none.Console());
    CHECK(none.HasFileManager());

    const auto game_mode = ReadSteamSession(Lookup({{"SteamGameId", "123"}, {"GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0"}, {"SteamDeck", "1"}}));
    CHECK(game_mode.started_by_steam);
    CHECK(game_mode.gamescope);
    CHECK(game_mode.steam_deck);
    CHECK(game_mode.Console());
    CHECK_FALSE(game_mode.HasFileManager());

    CHECK(ReadSteamSession(Lookup({{"XDG_CURRENT_DESKTOP", "gamescope"}})).gamescope);
    CHECK(ReadSteamSession(Lookup({{"SteamTenfoot", "1"}})).gamepad_ui);
    const auto big_picture = ReadSteamSession(Lookup({{"SteamGamepadUI", "1"}, {"SteamAppId", "7"}}));
    CHECK(big_picture.Console());
    CHECK(big_picture.HasFileManager()); // a desktop is behind Big Picture
    CHECK_FALSE(ReadSteamSession(Lookup({{"SteamGamepadUI", "0"}, {"SteamDeck", "0"}})).Console());

    CHECK(platform::DesktopAddress("https://gamebanana.com/mods/1", big_picture) == "steam://openurl/https://gamebanana.com/mods/1");
    CHECK(platform::DesktopAddress("https://gamebanana.com/mods/1", none) == "https://gamebanana.com/mods/1");
    CHECK(platform::DesktopAddress("file:///home/deck/Games", big_picture) == "file:///home/deck/Games");

    CHECK(platform::SteamDeckBoard("Valve\n", "Jupiter\n"));
    CHECK(platform::SteamDeckBoard("Valve", "Galileo"));
    CHECK_FALSE(platform::SteamDeckBoard("ASUSTeK COMPUTER INC.", "ROG Ally RC71L"));
    CHECK_FALSE(platform::SteamDeckBoard("", ""));
}

TEST_CASE("Steam's video driver: XWayland only when Steam started it on a Wayland desktop") {
    using platform::SteamVideoDriver;
    std::map<std::string, std::string> wayland_desktop = {{"SteamAppId", "7"}, {"WAYLAND_DISPLAY", "wayland-0"}, {"DISPLAY", ":0"}};
    CHECK(SteamVideoDriver(Lookup(wayland_desktop)) == "x11");
    auto with = [&](const char *name, const char *value) {
        auto vars = wayland_desktop;
        vars[name] = value;
        return SteamVideoDriver(Lookup(vars));
    };
    CHECK(with("GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0").empty()); // gamescope is X11 already
    CHECK(with("SDL_VIDEO_DRIVER", "wayland").empty());                // the player's choice
    CHECK(with("SDL_VIDEODRIVER", "wayland").empty());
    CHECK(with("INFINITY_STEAM_X11", "0").empty());
    CHECK(SteamVideoDriver(Lookup({{"WAYLAND_DISPLAY", "wayland-0"}, {"DISPLAY", ":0"}})).empty()); // not from Steam
    CHECK(SteamVideoDriver(Lookup({{"SteamAppId", "7"}, {"DISPLAY", ":0"}})).empty());              // an X11 desktop
}

TEST_CASE("Steam installs: the places, libraryfolders.vdf, each library once") {
    const auto candidates = system::SteamRootCandidates("/home/deck");
    CHECK(std::find(candidates.begin(), candidates.end(), fs::path("/home/deck/.var/app/com.valvesoftware.Steam/.local/share/Steam")) != candidates.end());
    CHECK(std::find(candidates.begin(), candidates.end(), fs::path("/home/deck/.steam/debian-installation")) != candidates.end());
    CHECK(system::SteamRootCandidates({}).empty());

    const std::string vdf = "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"/home/deck/.local/share/Steam\"\n\t\t\"label\"\t\t\"\"\n"
                            "\t\t\"apps\"\n\t\t{\n\t\t\t\"228980\"\t\t\"1\"\n\t\t}\n\t}\n\t\"1\"\n\t{\n\t\t\"Path\"\t\t\"/run/media/deck/SD card\"\n\t}\n"
                            "\t\"2\"\n\t{\n\t\t\"path\"\t\t\"D:\\\\SteamLibrary\"\n\t\t\"pathology\"\t\t\"/not/one\"\n\t}\n}\n";
    CHECK(system::ParseLibraryFolders(vdf) == std::vector<std::string>{"/home/deck/.local/share/Steam", "/run/media/deck/SD card", "D:\\SteamLibrary"});
    CHECK(system::ParseLibraryFolders("").empty());

    const fs::path base = fs::temp_directory_path() / "infinity-tests" / "steam-installs";
    fs::remove_all(base);
    const fs::path root = base / "home/.local/share/Steam", card = base / "card";
    fs::create_directories(root / "steamapps");
    fs::create_directories(card / "steamapps/common/Proton 9.0");
    std::ofstream(card / "steamapps/common/Proton 9.0/proton") << "#!/usr/bin/env python3\n";
    auto quoted = [](const fs::path &p) { // as Steam writes it: a \ doubled
        std::string s;
        for (const char c : platform::ToUtf8(p)) s += c == '\\' ? std::string("\\\\") : std::string(1, c);
        return s;
    };
    std::ofstream(root / "steamapps/libraryfolders.vdf")
        << "\"libraryfolders\" { \"0\" { \"path\" \"" << quoted(root) << "\" } \"1\" { \"path\" \"" << quoted(card)
        << "\" } \"2\" { \"path\" \"" << quoted(base / "card taken out") << "\" } }";
    const auto libs = system::SteamLibraries(root);
    REQUIRE(libs.size() == 2); // the card taken out is not there
    CHECK(libs[1].filename() == "card");
    const auto protons = system::FindProtonsIn(libs[1] / "steamapps" / "common");
    REQUIRE(protons.size() == 1);
    CHECK(protons[0].id == "proton:Proton 9.0");

    const auto roots = system::ExistingSteamRoots({base / "nothing", root, root});
    CHECK(roots.size() == 1);
#if !defined(_WIN32)
    // ~/.steam/steam is a link to ~/.local/share/Steam: one Steam, by its real path
    fs::create_directories(base / "home/.steam");
    fs::create_directory_symlink(root, base / "home/.steam/steam");
    const auto linked = system::ExistingSteamRoots(system::SteamRootCandidates(base / "home"));
    REQUIRE(linked.size() == 1);
    CHECK(linked[0] == fs::canonical(root));
#endif
    fs::remove_all(base);
}

#if !defined(_WIN32)

TEST_CASE("a program without its execute bit can be run, and PATH finds programs") {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "modes";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path program = dir / "Game-x86_64.AppImage";
    std::ofstream(program) << "#!/bin/sh\nexit 0\n";
    fs::permissions(program, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
    CHECK(platform::MakeExecutable(program));
    const fs::perms now = fs::status(program).permissions();
    CHECK((now & fs::perms::owner_exec) != fs::perms::none);
    CHECK((now & fs::perms::group_exec) != fs::perms::none);
    CHECK((now & fs::perms::others_exec) == fs::perms::none); // others could not read it
    CHECK_FALSE(platform::MakeExecutable(dir / "missing"));
    fs::remove_all(dir);

    CHECK_FALSE(platform::FindOnPath("sh").empty());
    CHECK(platform::FindOnPath("infinity-no-such-program").empty());
}

TEST_CASE("uninstall: a guarded folder reached through a link is still guarded") {
    const fs::path base = fs::temp_directory_path() / "infinity-tests" / "guard-links";
    fs::remove_all(base);
    fs::create_directories(base / "var/home/deck/Games");
    fs::create_directory_symlink(base / "var/home", base / "home");
    const std::vector<fs::path> guarded = {base / "var/home/deck"};
    CHECK(games::PathGuarded(base / "home/deck", guarded));
    CHECK(games::PathGuarded(base / "home", guarded)); // it holds the guarded one
    CHECK_FALSE(games::PathGuarded(base / "home/deck/Games/mkw", guarded));
    fs::remove_all(base);
}

TEST_CASE("processes: a game started from the launcher's AppImage gets none of its variables") {
    setenv("APPIMAGE", "/home/p/Infinity-Launcher-x86_64.AppImage", 1);
    setenv("OWD", "/home/p", 1);
    system::ProcessSpec spec;
    spec.program = "/bin/sh";
    spec.args = {"-c", "echo \"${APPIMAGE-none} ${OWD-none} ${INFINITY_KEPT-none}\""};
    spec.env["INFINITY_KEPT"] = "kept";
    spec.capture_output = true;
    std::mutex mutex;
    std::vector<std::string> lines;
    system::NativeProcessLauncher launcher;
    std::string error;
    {
        auto process = launcher.Start(
            spec,
            [&](const std::string &line) {
                const std::lock_guard lock(mutex);
                lines.push_back(line);
            },
            &error);
        REQUIRE_MESSAGE(process, error);
        CHECK(process->Wait(10000) == 0);
    }
    unsetenv("APPIMAGE");
    unsetenv("OWD");
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "none none kept");
}

#endif
