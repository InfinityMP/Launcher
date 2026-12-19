// The files a setup asks for besides the player's copy: each is asked for as what it is (the console's keys are a file,
// not a folder), and one missing or of the wrong kind is said before anything is built.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameService.h"
#include "core/games/RecompManifest.h"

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

TEST_CASE("inputs: only the player's copy can be a folder; every other file is asked for as a file") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const GameDescriptor &game : catalog.All())
        for (const ManifestInput &in : game.manifest.inputs) {
            CAPTURE(game.Id());
            CAPTURE(in.id);
            CHECK((in.file || in.folder));
            if (in.id != "game") CHECK((in.file && !in.folder));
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
