#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <vector>

#include "core/system/NativeProcessLauncher.h"
#include "core/system/Runners.h"

namespace fs = std::filesystem;
using namespace infinity::core::system;

namespace {

RunnerInfo Proton(const char *name, const char *version) {
    RunnerInfo r;
    r.kind = RunnerInfo::Kind::Proton;
    r.name = name;
    r.version = version;
    r.id = std::string("proton:") + name;
    r.path = std::string("/steam/") + name + "/proton";
    return r;
}

} // namespace

TEST_CASE("runners: native, then GE-Proton newest, then Valve's Proton (Experimental first), then Wine") {
    RunnerInfo wine;
    wine.kind = RunnerInfo::Kind::Wine;
    wine.name = "Wine";
    std::vector<RunnerInfo> runners = {wine, Proton("Proton 8.0", "8.0-5"), Proton("GE-Proton9-20", "GE-Proton9-20"),
                                       Proton("Proton 9.0 (Beta)", "9.0-203"), NativeRunner().Info(),
                                       Proton("Proton - Experimental", "experimental-9.0-20250101"),
                                       Proton("GE-Proton10-3", "GE-Proton10-3")};
    SortRunners(runners);
    std::vector<std::string> names;
    for (const RunnerInfo &r : runners) names.push_back(r.name);
    CHECK(names == std::vector<std::string>{"Native", "GE-Proton10-3", "GE-Proton9-20", "Proton - Experimental",
                                            "Proton 9.0 (Beta)", "Proton 8.0", "Wine"});
}

TEST_CASE("runners: Proton's version file and the Protons under a Steam root") {
    CHECK(ParseProtonVersionFile("1718294800 proton-9.0-203\n") == "9.0-203");
    CHECK(ParseProtonVersionFile("1700000000 GE-Proton9-20") == "GE-Proton9-20");
    CHECK(ParseProtonVersionFile("") == "");

    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "steam";
    fs::remove_all(root);
    fs::create_directories(root / "steamapps/common/Proton 9.0");
    fs::create_directories(root / "compatibilitytools.d/GE-Proton9-20");
    fs::create_directories(root / "steamapps/common/Not a Proton");
    std::ofstream(root / "steamapps/common/Proton 9.0/proton") << "#!/usr/bin/env python3\n";
    std::ofstream(root / "steamapps/common/Proton 9.0/version") << "1718294800 proton-9.0-203\n";
    std::ofstream(root / "compatibilitytools.d/GE-Proton9-20/proton") << "#!/usr/bin/env python3\n";
    auto found = FindProtons(root);
    SortRunners(found);
    REQUIRE(found.size() == 2);
    CHECK(found[0].name == "GE-Proton9-20");
    CHECK(found[1].version == "9.0-203");
}

TEST_CASE("runners: Proton and Wine wrap a Windows program with the game's own prefix") {
    ProcessSpec game;
    game.program = "/games/mtf/mtf-recomp.exe";
    game.args = {"--mod", "mtfmp"};
    const ProtonRunner proton(Proton("GE-Proton9-20", "GE-Proton9-20"), "/home/p/.local/share/Steam");
    const fs::path prefix = fs::temp_directory_path() / "infinity-tests" / "prefix";
    const ProcessSpec p = proton.Wrap(game, prefix.string());
    CHECK(p.program == "/steam/GE-Proton9-20/proton");
    CHECK(p.args == std::vector<std::string>{"run", "/games/mtf/mtf-recomp.exe", "--mod", "mtfmp"});
    CHECK(p.env.at("STEAM_COMPAT_DATA_PATH") == prefix.string());
    CHECK(p.env.at("STEAM_COMPAT_CLIENT_INSTALL_PATH") == "/home/p/.local/share/Steam");
    CHECK(fs::is_directory(prefix));
    CHECK(proton.CanRun("x.EXE"));
    CHECK_FALSE(proton.CanRun("mkw"));

    RunnerInfo wine_info;
    wine_info.kind = RunnerInfo::Kind::Wine;
    wine_info.path = "/usr/bin/wine";
    const ProcessSpec w = WineRunner(wine_info).Wrap(game, prefix.string());
    CHECK(w.program == "/usr/bin/wine");
    CHECK(w.args.front() == "/games/mtf/mtf-recomp.exe");
    CHECK(w.env.at("WINEPREFIX") == prefix.string());
}

TEST_CASE("processes: output comes line by line, and the exit code") {
    ProcessSpec spec;
#if defined(_WIN32)
    spec.program = std::getenv("ComSpec") ? std::getenv("ComSpec") : "C:\\Windows\\System32\\cmd.exe";
    spec.args = {"/c", "echo first&& echo second %INFINITY_TEST%&& exit 3"};
#else
    spec.program = "/bin/sh";
    spec.args = {"-c", "echo first; echo second $INFINITY_TEST; exit 3"};
#endif
    spec.env["INFINITY_TEST"] = "env";
    spec.capture_output = true;
    spec.new_console = true;
    std::mutex mutex;
    std::vector<std::string> lines;
    NativeProcessLauncher launcher;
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
        CHECK(process->Wait(10000) == 3);
    } // the reader has finished once the process is gone
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].starts_with("first"));
    CHECK(lines[1].starts_with("second env"));

    ProcessSpec missing;
    missing.program = (fs::temp_directory_path() / "infinity-no-such-program").string();
    CHECK_FALSE(launcher.Start(missing, {}, &error));
    CHECK_FALSE(error.empty());
}
