// The files a setup asks for besides the player's copy: each is asked for as what it is (the console's keys are a file,
// not a folder), and one missing or of the wrong kind is said before anything is built.
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameService.h"
#include "core/games/RecompManifest.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

fs::path Root(const char *name) {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

fs::path Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
    return file;
}

class MemoryStore final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override {
        entries = list;
        return true;
    }
    std::vector<LibraryEntry> entries;
};

class NoProbe final : public system::ISystemProbe {
  public:
    system::SystemReport Scan() override { return {}; }
    std::unique_ptr<system::IRunner> MakeRunner(const system::RunnerInfo &) override { return nullptr; }
};

class NoDownloads final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};

class NoProcesses final : public system::IProcessLauncher {
  public:
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler, std::string *) override { return nullptr; }
};

} // namespace

TEST_CASE("inputs: only the player's copy, and Diablo III's DLC (a folder of NSPs), can be folders; every other file is asked for as a file") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const GameDescriptor &game : catalog.All())
        for (const ManifestInput &in : game.manifest.inputs) {
            CAPTURE(game.Id());
            CAPTURE(in.id);
            CHECK((in.file || in.folder));
            if (in.id != "game" && !(game.Id() == "diablo3" && in.id == "dlc")) CHECK((in.file && !in.folder));
        }
    const ManifestInput *keys = catalog.Find("mk8")->manifest.Input("prod_keys");
    REQUIRE(keys);
    CHECK_FALSE(keys->optional);
    CHECK(keys->extensions == std::vector<std::string>{"keys"});
    // a copy whose formats are not told stays a folder, as it was
    const auto old = ParseRecompManifest(R"({"schema": 1, "id": "x", "inputs": [{"id": "game"}]})", nullptr);
    if (old) CHECK_FALSE(old->Input("game")->file);
}

TEST_CASE("inputs: the keys' folder instead of the file, or no keys, is found before the build") {
    const fs::path root = Root("inputs");
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const RecompManifest &mk8 = catalog.Find("mk8")->manifest;
    const fs::path keys = Touch(root / "keys" / "prod.keys"), update = Touch(root / "update.nsp");
    auto missing = [&](const InputPaths &given) {
        const ManifestInput *in = MissingInput(mk8, given);
        return in ? in->id : std::string();
    };
    CHECK(missing({{"update", update}, {"prod_keys", keys}}).empty()); // the DLC may be gone without
    CHECK(missing({{"update", update}}) == "prod_keys");
    CHECK(missing({{"update", update}, {"prod_keys", keys.parent_path()}}) == "prod_keys");
    CHECK(missing({{"update", update}, {"prod_keys", root / "gone.keys"}}) == "prod_keys");
    CHECK(missing({{"update", update}, {"prod_keys", keys}, {"dlc1", root / "gone.nsp"}}) == "dlc1");

    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mk8";
    e.install = root / "mk8"; // unpacked already: a fresh one would need this computer to have the disk space
    for (const char *program : {"Launcher.exe", "AppRun", "portable.txt"}) Touch(e.install / program);
    store.entries.push_back(e);
    GameLibrary library(catalog, store, root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, root / "data");
    REQUIRE(service.Plan("mk8").blocker.empty());
    REQUIRE(service.Plan("mk8").needs_copy);
    REQUIRE_FALSE(service.Plan("mk8").package);
    std::string error;
    CHECK_FALSE(service.StartSetup("mk8", Touch(root / "game.nsp"), {{"update", update}, {"prod_keys", keys.parent_path()}}, false, &error));
    CHECK(error == "missing");
    CHECK(store.entries.front().inputs.empty()); // a wrong file is not remembered
}

namespace {

// Mario Kart World unpacked for both systems, not set up yet, and a .nup the explorer copied from a share.
struct ShareSetup {
    fs::path root, install, shares, nup;
    MemoryStore store;
    BuiltInCatalog catalog{infinity::app::EmbeddedGames()};
    NoProbe probe;
    NoDownloads downloads;
    ShareSetup(const char *name) : root(Root(name)), install(root / "mkw"), shares(root / "data" / "cache" / "shares") {
        nup = Touch(shares / "7" / "mkw.nup", "the game");
        for (const char *f : {"mkw.exe", "AppRun", "setup/python/python.exe", "setup/python/bin/python3", "setup/src/tools/prepare/prepare.py"})
            Touch(install / f);
        Touch(install / "recompdata" / "mods" / "mkwmp" / "mod.json", R"({"version":"99.0.0"})");
        LibraryEntry e;
        e.game_id = "mkw", e.install = install;
        store.entries.push_back(e);
    }
};

// The recomp's setup: it leaves what it was told to, or fails.
class MkwPrepare final : public system::IProcessLauncher {
  public:
    explicit MkwPrepare(fs::path install) : data_(std::move(install) / "recompdata") {}
    bool works = true;
    system::ProcessSpec last;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler, std::string *) override {
        class Ended final : public system::IProcess {
          public:
            explicit Ended(int code) : code_(code) {}
            int64_t Pid() const override { return 1; }
            std::optional<int> ExitCode() override { return code_; }
            std::optional<int> Wait(int) override { return code_; }
            void Stop(bool) override {}

          private:
            int code_;
        };
        last = spec;
        if (works)
            for (const char *f : {"exefs/main", "mkwgame.dll", "mkwgame.id", "spirv/shaders.pack"}) Touch(data_ / f);
        return std::make_unique<Ended>(works ? 0 : 1);
    }

  private:
    fs::path data_;
};

SetupSnapshot Ended(const GameService &service) {
    for (int i = 0; i < 500 && service.Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return service.Setup();
}

} // namespace

TEST_CASE("share copies: a game that reads its copy in place gets the very file copied, kept in its folder") {
    ShareSetup s("share-in-place");
    GameLibrary library(s.catalog, s.store, s.root / "no-rl");
    MkwPrepare processes(s.install);
    GameService service(library, s.probe, s.downloads, processes, s.root / "data");
    std::string error;
    processes.works = false;
    REQUIRE_MESSAGE(service.StartSetup("mkw", s.nup, {}, true, &error), error);
    CHECK(Ended(service).phase == SetupSnapshot::Phase::Failed);
    const fs::path kept = s.install / "game-files" / "mkw.nup";
    CHECK(fs::exists(kept)); // a failed setup keeps it for the next try
    CHECK_FALSE(fs::exists(s.nup));
    CHECK(s.store.entries.front().copy == kept);
    CHECK(std::any_of(processes.last.args.begin(), processes.last.args.end(), [&](const std::string &a) { return a.find("game-files") != std::string::npos; }));
    service.ClearShareCopies();
    CHECK(fs::exists(kept));

    processes.works = true;
    REQUIRE_MESSAGE(service.StartSetup("mkw", kept, {}, true, &error), error); // "Use it"
    const SetupSnapshot done = Ended(service);
    CHECK_MESSAGE(done.phase == SetupSnapshot::Phase::Done, done.error);
    CHECK(fs::exists(kept));
}

TEST_CASE("share copies: one the setup copied from goes once it is done; an unfinished setup's stays") {
    ShareSetup s("share-copied");
    Touch(s.shares / "8" / "given-up.nup");
    GameLibrary library(s.catalog, s.store, s.root / "no-rl");
    MkwPrepare processes(s.install);
    GameService service(library, s.probe, s.downloads, processes, s.root / "data");
    std::string error;
    processes.works = false;
    REQUIRE_MESSAGE(service.StartSetup("mkw", s.nup, {}, false, &error), error);
    CHECK(Ended(service).phase == SetupSnapshot::Phase::Failed);
    {
        // a start at which the list has not come yet: no game is described
        const BuiltInCatalog nothing(std::vector<GameFiles>{});
        GameLibrary bare(nothing, s.store, s.root / "no-rl");
        Touch(s.shares / "9" / "given-up.nup");
        GameService(bare, s.probe, s.downloads, processes, s.root / "data").ClearShareCopies();
        CHECK(fs::exists(s.nup));
        CHECK_FALSE(fs::exists(s.shares / "9"));
    }
    Touch(s.shares / "8" / "given-up.nup");
    service.ClearShareCopies();
    CHECK(fs::exists(s.nup));
    CHECK_FALSE(fs::exists(s.shares / "8"));
    processes.works = true;
    Touch(s.install / "recompdata" / "romfs" / "x");
    Touch(s.install / "recompdata" / "recomplauncher-ready");
    REQUIRE_MESSAGE(service.StartSetup("mkw", s.nup, {}, false, &error), error);
    CHECK(Ended(service).phase == SetupSnapshot::Phase::Done);
    CHECK_FALSE(fs::exists(s.shares / "7"));
}

TEST_CASE("share copies: the copy kept with a game follows it to a new library folder") {
    ShareSetup s("share-moved");
    const fs::path old_home = s.root / "library" / "mkw", copy = old_home / "game-files" / "mkw.nup";
    fs::create_directories(old_home.parent_path());
    fs::rename(s.install, old_home);
    Touch(copy);
    Touch(old_home / "recompdata" / "mkw.ini", "lang = en\nromfs = " + infinity::core::platform::ToUtf8(copy) + "\n");
    s.store.entries.front().install = old_home, s.store.entries.front().copy = copy;
    GameLibrary library(s.catalog, s.store, s.root / "no-rl");
    GameLibrary::UseLibraryRoot(s.root / "library");
    NoProcesses processes;
    GameService service(library, s.probe, s.downloads, processes, s.root / "data");
    std::string error;
    REQUIRE_MESSAGE(service.MoveLibrary(s.root / "elsewhere", &error), error);
    for (int i = 0; i < 500 && service.LibraryMove().phase == LibraryMoveSnapshot::Phase::Moving; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    GameLibrary::UseLibraryRoot({});
    const fs::path now = s.root / "elsewhere" / "mkw" / "game-files" / "mkw.nup";
    CHECK(fs::exists(now));
    CHECK(s.store.entries.front().copy == now.lexically_normal());
    std::ifstream in(s.root / "elsewhere" / "mkw" / "recompdata" / "mkw.ini");
    const std::string ini((std::istreambuf_iterator<char>(in)), {});
    CHECK(ini.find(infinity::core::platform::ToUtf8(now)) != std::string::npos);
}
