#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <miniz.h>

#include "core/platform/Paths.h"
#include "core/update/UpdateInstall.h"
#include "core/update/UpdatePackage.h"

using namespace infinity::core::update;
namespace fs = std::filesystem;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Write(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

void Zip(const fs::path &zip, const std::vector<std::pair<std::string, std::string>> &files) {
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, text] : files) REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), text.data(), text.size(), MZ_BEST_SPEED));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

class FakeHost final : public IInstallHost {
  public:
    bool launcher_closes = true;
    std::vector<fs::path> started;
    bool WaitForExit(int64_t, int) override { return launcher_closes; }
    bool Start(const fs::path &program, const std::vector<std::string> &, std::string *) override {
        started.push_back(program);
        return true;
    }
};

// A launcher installed in root/app (its program, a second file and a library), its data in root/data.
struct Installed {
    fs::path root, app, data, program;
    explicit Installed(const char *name) : root(Fresh(name)), app(root / "app"), data(root / "data"), program(app / "My Launcher.exe") {
        Write(program, "old launcher");
        Write(app / "infinity-updater.exe", "old updater");
        Write(app / "keep.txt", "untouched");
        Write(data / "cache" / "old" / "a.bin", "cached");
        Write(data / "settings.json", "{}");
    }
    UpdateJob Job(const fs::path &package) const {
        UpdateJob job;
        job.pid = 42;
        job.package = package;
        job.launcher = program;
        job.roots = {app, data};
        job.from_version = "0.1.0", job.version = "0.2.0";
        job.relaunch_args = {"--page", "home"};
        return job;
    }
};

} // namespace

TEST_CASE("update: a step names a place under {install} or {data}, never above it") {
    const UpdateRoots roots{"/opt/l", "/home/p/data"};
    CHECK(ResolveUpdatePath("{data}/cache/x", roots) == fs::path("/home/p/data") / "cache" / "x");
    CHECK(ResolveUpdatePath("{install}\\lib\\a.dll", roots) == fs::path("/opt/l") / "lib" / "a.dll");
    CHECK(ResolveUpdatePath("{data}", roots).empty());
    CHECK(ResolveUpdatePath("{data}/", roots).empty());
    CHECK(ResolveUpdatePath("{data}/../x", roots).empty());
    CHECK(ResolveUpdatePath("{data}/a/../../x", roots).empty());
    CHECK(ResolveUpdatePath("{data}/C:/x", roots).empty());
    CHECK(ResolveUpdatePath("{home}/x", roots).empty());
    CHECK(ResolveUpdatePath("/etc/passwd", roots).empty());
    CHECK(ResolveUpdatePath("{data}x", roots).empty());
}

TEST_CASE("update: update.json read whole, or refused whole") {
    std::string error;
    const auto m = ParseUpdateManifest(R"({"format": 1, "version": "0.2.0", "post_install": [
        {"op": "mkdir", "path": "{data}/mods"},
        {"op": "move", "from": "{data}/cache/old", "to": "{data}/cache/new", "optional": true, "replace": true},
        {"op": "copy", "from": "{install}/a", "to": "{data}/a"},
        {"op": "remove", "path": "{install}/old.dll"}]})",
                                       &error);
    REQUIRE(m);
    CHECK(m->version == "0.2.0");
    REQUIRE(m->post_install.size() == 4);
    CHECK(m->post_install[1].op == PostInstallStep::Op::Move);
    CHECK(m->post_install[1].optional);
    CHECK(m->post_install[1].replace);
    CHECK(DescribeStep(m->post_install[1]) == "move {data}/cache/old -> {data}/cache/new");

    CHECK_FALSE(ParseUpdateManifest(R"({"format": 2})", &error));
    CHECK_FALSE(ParseUpdateManifest(R"({"format": 1, "post_install": [{"op": "run", "path": "{data}/x"}]})", &error));
    CHECK(error.find("unknown op") != std::string::npos);
    CHECK_FALSE(ParseUpdateManifest(R"({"format": 1, "post_install": [{"op": "remove", "path": "{data}/../.."}]})", &error));
    CHECK(ParseUpdateManifest(R"({"format": 1})", &error)); // no steps
}

TEST_CASE("update: the job the launcher hands over reads back; one not whole is refused") {
    UpdateJob job;
    job.pid = 1234;
    job.package = fs::path("C:/d/updates/p.zip");
    job.roots = {fs::path("C:/Program Files/Infinity"), fs::path("C:/d")};
    job.launcher = job.roots.install / "infinity-launcher.exe";
    job.from_version = "0.1.0", job.version = "0.2.0";
    job.relaunch = false;
    job.relaunch_args = {"--page", "home"};
    std::string error;
    const auto back = ReadUpdateJob(WriteUpdateJob(job), &error);
#if defined(_WIN32)
    REQUIRE(back);
    CHECK(back->pid == 1234);
    CHECK(back->launcher == job.launcher);
    CHECK_FALSE(back->relaunch);
    CHECK(back->relaunch_args == job.relaunch_args);
#endif
    job.launcher = fs::temp_directory_path() / "elsewhere" / "x.exe"; // not in the install folder
    CHECK_FALSE(ReadUpdateJob(WriteUpdateJob(job), &error));
    CHECK_FALSE(ReadUpdateJob("{}", &error));
}

TEST_CASE("update: the release's program names, whatever the installed one is called") {
    CHECK(IsLauncherProgram("Infinity-Launcher-x86_64.AppImage"));
    CHECK(IsLauncherProgram("infinity-launcher.exe"));
    CHECK(IsLauncherProgram("infinity-launcher-windows-x64.exe"));
    CHECK_FALSE(IsLauncherProgram("infinity-updater.exe"));
}

TEST_CASE("update: a package installs in place, its steps run, the launcher starts again") {
    const Installed l("update-zip");
    const fs::path package = l.data / "updates" / "infinity-launcher-windows-x64.zip";
    fs::create_directories(package.parent_path());
    Zip(package, {{"infinity-launcher.exe", "new launcher"},
                  {"infinity-updater.exe", "new updater"},
                  {"lib/extra.dll", "new library"},
                  {"update.json", R"({"format": 1, "version": "0.2.0", "post_install": [
                      {"op": "move", "from": "{data}/cache/old", "to": "{data}/cache/new"},
                      {"op": "mkdir", "path": "{data}/profiles"},
                      {"op": "move", "from": "{data}/not-there", "to": "{data}/x", "optional": true}]})"}});
    FakeHost host;
    UpdateInstaller installer(l.Job(package), host);
    REQUIRE(installer.Run());
    CHECK(installer.Snapshot().stage == InstallProgress::Stage::Done);
    CHECK(Read(l.program) == "new launcher"); // the program keeps its own name
    CHECK(Read(l.app / "infinity-updater.exe") == "new updater");
    CHECK(Read(l.app / "lib" / "extra.dll") == "new library");
    CHECK(Read(l.app / "keep.txt") == "untouched");
    CHECK_FALSE(fs::exists(l.app / "update.json"));
    CHECK_FALSE(fs::exists(l.app / "infinity-launcher.exe"));
    CHECK(Read(l.data / "cache" / "new" / "a.bin") == "cached");
    CHECK(fs::is_directory(l.data / "profiles"));
    CHECK_FALSE(fs::exists(fs::path(l.program.native() + fs::path(".old").native())));
    CHECK_FALSE(fs::exists(package));
    CHECK_FALSE(fs::exists(l.data / "updates" / "staged"));
    REQUIRE(host.started.size() == 1);
    CHECK(host.started[0] == l.program);
}

TEST_CASE("update: the program alone replaces the program") {
    const Installed l("update-bare");
    const fs::path package = l.data / "updates" / "infinity-launcher-windows-x64.exe";
    Write(package, "new launcher");
    FakeHost host;
    UpdateJob job = l.Job(package);
    job.relaunch = false; // the player had quit: installed, not started
    UpdateInstaller installer(job, host);
    REQUIRE(installer.Run());
    CHECK(Read(l.program) == "new launcher");
    CHECK(Read(l.app / "infinity-updater.exe") == "old updater");
    CHECK(host.started.empty());
}

TEST_CASE("update: a step that fails puts every file back; a launcher that stays open is waited for, then given up") {
    const Installed l("update-fail");
    const fs::path package = l.data / "updates" / "p.zip";
    fs::create_directories(package.parent_path());
    Zip(package, {{"infinity-launcher.exe", "new launcher"},
                  {"lib/extra.dll", "new library"},
                  {"update.json", R"({"format": 1, "post_install": [{"op": "move", "from": "{data}/not-there", "to": "{data}/x"}]})"}});
    FakeHost host;
    UpdateInstaller installer(l.Job(package), host);
    CHECK_FALSE(installer.Run());
    const InstallProgress s = installer.Snapshot();
    CHECK(s.stage == InstallProgress::Stage::Failed);
    CHECK(s.failed_at == InstallProgress::Stage::PostInstall);
    CHECK(s.rolled_back);
    CHECK(Read(l.program) == "old launcher");
    CHECK_FALSE(fs::exists(l.app / "lib" / "extra.dll"));
    CHECK(host.started.empty());

    FakeHost stuck;
    stuck.launcher_closes = false;
    UpdateInstaller waiting(l.Job(package), stuck);
    CHECK_FALSE(waiting.Run());
    CHECK(waiting.Snapshot().failed_at == InstallProgress::Stage::Waiting);
    CHECK(Read(l.program) == "old launcher");
}
