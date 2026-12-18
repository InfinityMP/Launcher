#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/SetupPlanner.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

HostFacts Windows(bool avx2 = true) {
    HostFacts h;
    h.platform = Platform::WindowsX64;
    h.avx2 = avx2;
    return h;
}

HostFacts Linux(bool proton) {
    HostFacts h;
    h.platform = Platform::LinuxX64;
    h.has_compat_runner = proton;
    return h;
}

} // namespace

TEST_CASE("plan: a fresh install downloads the package for this computer, the mod, and builds") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const InstallFacts facts = InspectInstall(*catalog.Find("mkw"), Fresh("plan-fresh"));
    SetupPlan plan = PlanSetup(facts, Windows(), true);
    REQUIRE(plan.package);
    CHECK(plan.package->name == "mkw-recomp-0.1.26-windows-x64.zip");
    CHECK(plan.install_mod);
    CHECK(plan.build);
    CHECK(plan.needs_copy);
    CHECK(plan.blocker.empty());

    plan = PlanSetup(facts, Windows(false), true);
    CHECK(plan.package->name == "mkw-recomp-0.1.26-windows-x64-noavx2.zip");
    plan = PlanSetup(facts, Linux(false), true);
    CHECK(plan.package->name == "mkw-recomp-0.1.26-x86_64.AppImage");
    CHECK_FALSE(plan.needs_compat_runner);
}

TEST_CASE("plan: MK8 comes from the official MK8-online, its AppImage on Linux (no Proton)") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const InstallFacts facts = InspectInstall(*catalog.Find("mk8"), Fresh("plan-mk8"));
    SetupPlan plan = PlanSetup(facts, Linux(false), true);
    REQUIRE(plan.package);
    CHECK(plan.package->repo == "Vnnc1/MK8-online");
    CHECK(plan.package->name == "MK8-online-0.8.0-linux-x86_64.AppImage");
    CHECK(plan.package->kind == AssetKind::AppImage);
    CHECK(plan.platform == Platform::LinuxX64);
    CHECK_FALSE(plan.needs_compat_runner);
    CHECK(plan.blocker.empty());
    plan = PlanSetup(facts, Windows(), true);
    REQUIRE(plan.package);
    CHECK(plan.package->name == "MK8-online-0.8.0-windows-x64-portable.zip");
}

TEST_CASE("plan: a Windows-only recomp on Linux runs through Proton, and says so when there is none") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const InstallFacts facts = InspectInstall(*catalog.Find("mtf"), Fresh("plan-proton"));
    SetupPlan plan = PlanSetup(facts, Linux(true), true);
    REQUIRE(plan.package);
    CHECK(plan.platform == Platform::WindowsX64);
    CHECK(plan.needs_compat_runner);
    CHECK(plan.blocker.empty());
    CHECK(PlanSetup(facts, Linux(false), true).blocker == "no-runner");
}

TEST_CASE("plan: a Recomp Launcher install that is set up only needs the mod; upstream MTF is swapped") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path mkw = Fresh("plan-rl-mkw");
    Touch(mkw / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
        "prepare":{"program":["x"],"done":["{data}/mkwgame.id"],"keeps_copy":true}})");
    Touch(mkw / "recompdata" / "mkwgame.id");
    SetupPlan plan = PlanSetup(InspectInstall(catalog, mkw), Windows(), false);
    CHECK_FALSE(plan.package);
    CHECK(plan.install_mod);
    CHECK_FALSE(plan.build); // MKWMP is a plugin: no rebuild

    const fs::path mtf = Fresh("plan-rl-mtf");
    Touch(mtf / "recomplauncher.json", R"({"format":1,"repo":"rafael-fj/mtf-recompiled","start":{"program":["mtf-recomp.exe"]},
        "prepare":{"program":["x"],"done":["{install}/mtf-game.dll"],"keeps_copy":true}})");
    Touch(mtf / "mtf-game.dll");
    plan = PlanSetup(InspectInstall(catalog, mtf), Windows(), false);
    REQUIRE(plan.package);
    CHECK(plan.swap);
    CHECK(plan.build);
    CHECK_FALSE(plan.needs_copy); // its setup keeps the copy
}

TEST_CASE("plan: Star Fox's mod changes its code, so adding it builds again") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("plan-starfox");
    Touch(dir / "recomp" / "VERSION", "1.2.4");
    Touch(dir / "recomp" / "launcher" / "preparer.py");
    Touch(dir / "recomp" / "build" / "full" / "recomp_main.exe");
    Touch(dir / "recomp" / "build" / "full" / "manifest.txt");
    const SetupPlan plan = PlanSetup(InspectInstall(catalog, dir), Windows(), false);
    CHECK(plan.install_mod);
    CHECK(plan.build);
    CHECK(plan.needs_copy);
}
