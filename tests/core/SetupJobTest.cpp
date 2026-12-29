#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include <miniz.h>

#include "core/games/GameCatalog.h"
#include "core/games/SetupJob.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

const char *kManifest = R"({"format":1,"name":"Test","repo":"test/recomp",
  "inputs":[{"id":"game","label":"x","formats":[{"type":"folder"}]}],
  "start":{"program":["game.exe","game"]},
  "prepare":{"program":["setup.exe"],"args":["--source={input:game}","--game","{data}"],
             "done":["{data}/built.bin"],"keeps_copy":true}})";

const char *kInfinity = R"({"id":"test","name":"Test","repo":"test/recomp",
  "packages":{"windows-x64":[{"repo":"test/recomp","tag":"v1","name":"pkg.zip","size":1,"sha256":
     "0000000000000000000000000000000000000000000000000000000000000000","strip":"*/"}]},
  "mod":{"id":"testmp","name":"TestMP","version":"1","asset":{"repo":"InfinityMP/mod","tag":"v1","name":"mod.zip","size":1,
     "sha256":"0000000000000000000000000000000000000000000000000000000000000000"},"mods_dir":"{data}/mods",
     "launch_args":["--mod","testmp"]}})";

void MakeZip(const fs::path &zip, const std::map<std::string, std::string> &entries) {
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

// "Downloads" by copying prepared files: what the job does with them is what is tested.
class FakeDownloader final : public system::IDownloader {
  public:
    fs::path source_dir;
    bool fail_hash = false;
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &on_progress, const std::atomic<bool> &) override {
        system::DownloadResult out;
        if (fail_hash) {
            out.status = system::DownloadResult::Status::HashMismatch;
            out.error = "SHA-256 differs";
            return out;
        }
        fs::create_directories(r.destination.parent_path());
        fs::copy_file(source_dir / r.destination.filename(), r.destination, fs::copy_options::overwrite_existing);
        if (on_progress) on_progress({1, 1, 0});
        out.status = system::DownloadResult::Status::Done;
        return out;
    }
};

class FakeProcess final : public system::IProcess {
  public:
    explicit FakeProcess(int code) : code_(code) {}
    int64_t Pid() const override { return 1; }
    std::optional<int> ExitCode() override { return code_; }
    std::optional<int> Wait(int) override { return code_; }
    void Stop(bool) override {}

  private:
    int code_;
};

// A recomp's setup: prints Recomp Launcher's protocol and writes the done file.
class FakeProcesses final : public system::IProcessLauncher {
  public:
    std::vector<std::string> lines;
    int code = 0;
    bool write_done = true;
    system::ProcessSpec last;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler on_line, std::string *) override {
        last = spec;
        for (const std::string &l : lines) on_line(l);
        if (write_done) {
            const fs::path data = spec.args.at(2);
            fs::create_directories(data);
            std::ofstream(data / "built.bin") << "x";
        }
        return std::make_unique<FakeProcess>(code);
    }
};

SetupSnapshot WaitDone(const SetupJob &job) {
    for (int i = 0; i < 500; ++i) {
        const auto s = job.Snapshot();
        if (s.phase != SetupSnapshot::Phase::Running) return s;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return job.Snapshot();
}

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

} // namespace

TEST_CASE("setup: the package, the mod, then the build, as Recomp Launcher runs it") {
    const BuiltInCatalog catalog({{kManifest, kInfinity}});
    REQUIRE(catalog.Errors().empty());
    const GameDescriptor &game = catalog.All().front();
    const fs::path dir = Fresh("setup-all");
    fs::create_directories(dir / "src");
    MakeZip(dir / "src" / "pkg.zip", {{"recomp/setup.exe", "exe"}, {"recomp/recomplauncher.json", kManifest}});
    MakeZip(dir / "src" / "mod.zip", {{"testmp/mod.json", "{}"}});

    FakeDownloader downloads;
    downloads.source_dir = dir / "src";
    FakeProcesses processes;
    processes.lines = {"compiling...", "progress 0.5 Building the game", "progress 1 Setup complete"};
    SetupJob job(downloads, processes);

    SetupRequest req;
    req.game = &game;
    req.install = dir / "install";
    req.copy = dir / "my copy";
    req.package = &game.infinity.packages.front().assets.front();
    req.downloads = dir / "downloads";
    REQUIRE(job.Start(req));
    const SetupSnapshot s = WaitDone(job);
    CHECK_MESSAGE(s.phase == SetupSnapshot::Phase::Done, (s.error_code + " " + s.error));
    CHECK(s.overall == doctest::Approx(1.0));
    CHECK(fs::exists(dir / "install" / "setup.exe"));                      // the top folder stripped
    CHECK(fs::exists(dir / "install" / "recompdata" / "mods" / "testmp" / "mod.json"));
    CHECK_FALSE(fs::exists(dir / "downloads" / "pkg.zip"));                // unpacked, then deleted
    CHECK(processes.last.env.at("RECOMPLAUNCHER") == "1");
    CHECK(processes.last.args.front().starts_with("--source="));
    CHECK(s.tail.back() == "progress 1 Setup complete");
}

TEST_CASE("setup: a package over an install leaves the saves and settings it also carries as the player has them") {
    const char *manifest = R"({"format":1,"name":"Test","repo":"test/recomp","start":{"program":["game.exe"]},
      "config":[{"id":"main","format":"ini","file":"{install}/game.ini"}],"saves":["{install}/userdata"]})";
    const BuiltInCatalog catalog({{manifest, kInfinity}});
    REQUIRE(catalog.Errors().empty());
    const GameDescriptor &game = catalog.All().front();
    const fs::path dir = Fresh("setup-over");
    auto put = [](const fs::path &file, const char *text) {
        fs::create_directories(file.parent_path());
        std::ofstream(file) << text;
    };
    auto read = [](const fs::path &file) {
        std::ifstream in(file);
        std::string line;
        std::getline(in, line);
        return line;
    };
    put(dir / "install" / "game.exe", "old");
    put(dir / "install" / "game.ini", "mine");
    put(dir / "install" / "userdata" / "save.dat", "mine");
    fs::create_directories(dir / "src");
    MakeZip(dir / "src" / "pkg.zip", {{"recomp/game.exe", "new"}, {"recomp/game.ini", "theirs"}, {"recomp/userdata/save.dat", "theirs"},
                                       {"recomp/userdata/new.dat", "new"}});
    FakeDownloader downloads;
    downloads.source_dir = dir / "src";
    FakeProcesses processes;
    SetupJob job(downloads, processes);
    SetupRequest req;
    req.game = &game;
    req.install = dir / "install";
    req.package = &game.infinity.packages.front().assets.front();
    req.install_mod = false;
    req.build = false;
    req.downloads = dir / "downloads";
    REQUIRE(job.Start(req));
    const SetupSnapshot s = WaitDone(job);
    CHECK_MESSAGE(s.phase == SetupSnapshot::Phase::Done, (s.error_code + " " + s.error));
    CHECK(read(dir / "install" / "game.exe") == "new");
    CHECK(read(dir / "install" / "game.ini") == "mine");
    CHECK(read(dir / "install" / "userdata" / "save.dat") == "mine");
    CHECK(read(dir / "install" / "userdata" / "new.dat") == "new");
}

TEST_CASE("setup: a refused copy, a failed build and a bad download say why") {
    const BuiltInCatalog catalog({{kManifest, kInfinity}});
    const GameDescriptor &game = catalog.All().front();
    const fs::path dir = Fresh("setup-fail");
    fs::create_directories(dir / "install");
    std::ofstream(dir / "install" / "setup.exe") << "exe";
    FakeDownloader downloads;
    FakeProcesses processes;
    SetupJob job(downloads, processes);
    SetupRequest req;
    req.game = &game;
    req.install = dir / "install";
    req.copy = dir / "copy";
    req.install_mod = false;
    req.downloads = dir / "downloads";

    processes.lines = {"wrong-input game not version 1.9.0"};
    processes.code = 1;
    processes.write_done = false;
    REQUIRE(job.Start(req));
    auto s = WaitDone(job);
    CHECK(s.phase == SetupSnapshot::Phase::Failed);
    CHECK(s.error_code == "wrong-input");

    processes.lines = {"Traceback...", "OSError: no space left"};
    REQUIRE(job.Start(req));
    s = WaitDone(job);
    CHECK(s.error_code == "build");
    CHECK(s.tail.back() == "OSError: no space left");

    // SPR Recomp's: why it failed, not the line that only says that it did
    processes.lines = {R"({"type": "error", "t": 0.1, "id": "spr.dest_unrelated", "params": {"path": "x"}})", R"({"type": "end", "t": 0.17, "result": "failed"})"};
    REQUIRE(job.Start(req));
    s = WaitDone(job);
    CHECK(s.error_code == "build");
    CHECK(s.error == "spr.dest_unrelated (path: x)");

    downloads.fail_hash = true;
    req.install_mod = true;
    req.build = false;
    REQUIRE(job.Start(req));
    s = WaitDone(job);
    CHECK(s.error_code == "hash");
}
