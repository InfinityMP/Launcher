#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/Library.h"
#include "core/games/NspExtractor.h"
#include "core/games/SetupJob.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

void Put(std::string &out, uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out += static_cast<char>(value >> (8 * i) & 0xFF);
}

// An NSP (a PFS0) holding these files.
std::string MakeNsp(const std::vector<std::pair<std::string, std::string>> &files) {
    std::string names, entries, data;
    for (const auto &[name, bytes] : files) {
        Put(entries, data.size(), 8), Put(entries, bytes.size(), 8), Put(entries, names.size(), 4), Put(entries, 0, 4);
        names += name + '\0';
        data += bytes;
    }
    std::string out = "PFS0";
    Put(out, files.size(), 4), Put(out, names.size(), 4), Put(out, 0, 4);
    return out + entries + names + data;
}

void Write(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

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

// nstool, as far as the extraction uses it: an NCA here is the text "<type> <title id> [patch] [locked]".
class FakeNstool final : public system::IProcessLauncher {
  public:
    std::vector<system::ProcessSpec> runs;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler on_line, std::string *) override {
        runs.push_back(spec);
        const std::string nca = Read(platform::FromUtf8(spec.args.back()));
        const bool based = std::find(spec.args.begin(), spec.args.end(), "--basenca") != spec.args.end();
        on_line("[NCA Header]");
        on_line("  Content Type:    " + nca.substr(0, nca.find(' ')));
        on_line("  ProgID:          0x" + nca.substr(nca.find(' ') + 1, 16));
        if (nca.find("locked") != std::string::npos) on_line("[WARNING] NCA Partition 0 not readable. (AES-CTR Key was not determined)");
        if (nca.find("patch") != std::string::npos && !based)
            on_line("[WARNING] NCA Partition 1 not readable. (Base NCA not supplied. Necessary for update NCA.)");
        for (size_t i = 0; i + 2 < spec.args.size(); ++i) {
            if (spec.args[i] != "-x") continue;
            const fs::path file = platform::FromUtf8(spec.args[i + 2]) / (spec.args[i + 1] == "/0" ? "main" : "data.bin");
            Write(file, based ? "updated" : "original");
            on_line("Saving " + platform::ToUtf8(file) + "...");
        }
        return std::make_unique<Ended>(0);
    }
};

class NoDownloads final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};

const std::string kGame = "010093801237c000";

struct Extraction {
    fs::path dir = fs::temp_directory_path() / "infinity-tests" / "nsp";
    NoDownloads downloads;
    FakeNstool nstool;
    std::atomic<bool> cancel{false};
    NspExtractor::Fault fault;
    NspExtractor::Request request;
    Extraction() {
        fs::remove_all(dir);
        Write(dir / "tools/nstool-1.9.2/nstool.exe", "x"); // there already: nothing is downloaded
        Write(dir / "prod.keys", "");
        Write(dir / "game.nsp", MakeNsp({{"a.nca", "Control " + kGame}, {"b.nca", "Program " + kGame + " the largest"}, {"m.cnmt.nca", "Meta " + kGame}}));
        Write(dir / "update.nsp", MakeNsp({{"c.nca", "Program " + kGame + " patch"}, {"t.tik", "ticket"}, {"d.nca", "Manual " + kGame}}));
        request = {{{kNspKeys, dir / "prod.keys"}, {kNspGame, dir / "game.nsp"}, {kNspUpdate, dir / "update.nsp"}},
                   "010093801237C000", dir / "work", dir / "tools", dir / "downloads", Platform::WindowsX64};
    }
    ~Extraction() { std::error_code ec; fs::remove_all(dir, ec); }
    std::optional<fs::path> Go() { return NspExtractor(downloads, nstool).Extract(request, [](double, const std::string &) {}, cancel, &fault); }
};

} // namespace

TEST_CASE("nsp: the game and its update become one folder, exefs and romfs with the update applied") {
    Extraction e;
    const auto copy = e.Go();
    CAPTURE(e.fault.code);
    REQUIRE(copy);
    CHECK(Read(*copy / "exefs/main") == "updated");
    CHECK(Read(*copy / "romfs/data.bin") == "updated");
    const auto &last = e.nstool.runs.back().args;
    CHECK(last.at(1) == platform::ToUtf8(e.dir / "prod.keys"));                             // the player's, where they are
    CHECK(std::find(last.begin(), last.end(), "--tik") != last.end());                      // the update's own key
    CHECK(fs::path(last.back()).filename() == "c.nca");
    CHECK_FALSE(fs::exists(e.dir / "work/game/b.nca")); // gigabytes not kept

    std::swap(e.request.files[kNspGame], e.request.files[kNspUpdate]); // the two the other way around
    const auto again = e.Go();
    REQUIRE(again);
    CHECK(Read(*again / "exefs/main") == "updated");
}

TEST_CASE("nsp: a game with no update to give is extracted alone") {
    Extraction e;
    e.request.files.erase(kNspUpdate);
    const auto copy = e.Go();
    REQUIRE(copy);
    CHECK(Read(*copy / "exefs/main") == "original");
    CHECK(NspInputs({"", ""}).size() == 2);
    CHECK(NspInputs({"", "2.1.0"}).size() == 3);
}

TEST_CASE("nsp: what is wrong with the files is said by its own code") {
    Extraction e;
    SUBCASE("keys that do not open the game") {
        Write(e.dir / "game.nsp", MakeNsp({{"b.nca", "Program " + kGame + " locked"}}));
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "nsp-keys");
    }
    SUBCASE("another game's") {
        Write(e.dir / "game.nsp", MakeNsp({{"b.nca", "Program 0100000000010000"}}));
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "nsp-file");
        CHECK(e.fault.detail == "game.nsp");
    }
    SUBCASE("the game twice, no update") {
        e.request.files[kNspUpdate] = e.dir / "game.nsp";
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "nsp-file");
    }
    SUBCASE("cut short") {
        const std::string whole = Read(e.dir / "game.nsp");
        Write(e.dir / "game.nsp", whole.substr(0, whole.size() - 4));
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "nsp-read");
    }
    SUBCASE("not an NSP") {
        Write(e.dir / "game.nsp", "PK");
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "nsp-read");
    }
    SUBCASE("stopped by the player") {
        e.cancel = true;
        CHECK_FALSE(e.Go());
        CHECK(e.fault.code == "cancelled");
    }
}

TEST_CASE("nsp: a name that would leave its folder is refused") {
    const fs::path nsp = fs::temp_directory_path() / "infinity-tests" / "names.nsp";
    for (const char *name : {"../x.nca", "..\\x.nca", "C:x.nca", ".."}) {
        Write(nsp, MakeNsp({{name, "x"}}));
        CHECK_FALSE(ListNsp(nsp));
    }
    Write(nsp, MakeNsp({{"x.nca", "abc"}}));
    const auto files = ListNsp(nsp);
    REQUIRE(files);
    CHECK(files->front().size == 3);
    fs::remove(nsp);
}

// nstool, then the recomp's setup, which takes the folder nstool filled.
class ToolThenSetup final : public system::IProcessLauncher {
  public:
    FakeNstool nstool;
    int setup_code = 0;
    std::string source, code_seen;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler on_line, std::string *error) override {
        if (spec.program.find("nstool") != std::string::npos) return nstool.Start(spec, on_line, error);
        source = spec.args.at(0).substr(std::string("--source=").size());
        code_seen = Read(platform::FromUtf8(source) / "exefs/main");
        if (setup_code == 0) Write(platform::FromUtf8(spec.args.at(1)) / "built.bin", "x");
        return std::make_unique<Ended>(setup_code);
    }
};

TEST_CASE("setup: a copy given as NSP files is extracted, built from, and not left behind") {
    const BuiltInCatalog catalog({{R"({"format":1,"name":"Test","repo":"test/recomp",
      "inputs":[{"id":"game","label":"x","formats":[{"type":"folder"}]}],"start":{"program":["game.exe","game"]},
      "prepare":{"program":["setup.exe"],"args":["--source={input:game}","{data}"],"done":["{data}/built.bin"],"keeps_copy":true}})",
                                   R"({"id":"test","name":"Test","repo":"test/recomp","nsp_copy":{"title_id":"010093801237C000","update":"2.1.0"}})"}});
    REQUIRE(catalog.Errors().empty());
    Extraction e;
    Write(e.dir / "install/setup.exe", "exe");
    ToolThenSetup processes;
    SUBCASE("built") { processes.setup_code = 0; }
    SUBCASE("the build fails") { processes.setup_code = 1; }
    SetupJob job(e.downloads, processes);
    SetupRequest req;
    req.game = &catalog.All().front();
    req.install = e.dir / "install";
    req.others = e.request.files;
    req.install_mod = false;
    req.downloads = e.request.downloads;
    req.tools = e.request.tools;
    REQUIRE(job.Start(req));
    for (int i = 0; i < 500 && job.Snapshot().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const SetupSnapshot s = job.Snapshot();
    CAPTURE(s.error_code + " " + s.error);
    CHECK((s.phase == SetupSnapshot::Phase::Done) == (processes.setup_code == 0));
    CHECK(processes.code_seen == "updated");
    CHECK_FALSE(fs::exists(e.dir / "install/.infinity-copy"));
    CHECK(fs::exists(e.dir / "game.nsp")); // the player's files stay
}

TEST_CASE("library: the files a setup was given are kept, by input") {
    LibraryEntry entry;
    entry.game_id = "dread";
    entry.install = fs::temp_directory_path() / "dread";
    entry.inputs[kNspGame] = fs::temp_directory_path() / "game.nsp";
    const auto read = ReadLibraryJson(WriteLibraryJson({entry}));
    REQUIRE(read.size() == 1);
    CHECK(read.front().inputs == entry.inputs);
}
