// Meeting without a server, and the programs of a game its player can run, as its infinity.json has them: any game's.
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/PlaySession.h"
#include "core/games/TaskJob.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;
using Meet = LaunchContext::Meet;

namespace {

#ifdef _WIN32
constexpr const char *kTool = "tools/py.exe", *kOther = "import.sh";
#else
constexpr const char *kTool = "import.sh", *kOther = "tools/py.exe";
#endif

const std::vector<GameFiles> kFiles = {{R"({"format":1,"name":"G","repo":"a/g","start":{"program":["g.exe"],"args":["--online"],"env":{"PLAY":"off"}}})",
                                        R"({"id":"g","name":"G","repo":"a/g","accepted_repos":["a/g"],"launch_adapter":"its-own","proof":["g.exe"],
    "connect":{"host":{"env":{"PLAY":"host"},"help":"H"},"join":{"env":{"PLAY":"{address}"},"args":["--to","{address}"],"help":"J"}},
    "tasks":[{"id":"faces","label":"Import faces","help":"Yours","program":["tools/py.exe","import.sh"],"args":["{install}/faces.py"],"env":{"UTF":"1"},
        "choices":[{"id":"pc","label":"From this PC"},{"id":"file","label":"From a file","args":["--file={file}"],"file":{"extensions":["dat","ffsd"]}}]},
        {"id":"plain","label":"Plain","program":["tools/py.exe","import.sh"]},{"id":"gone","label":"Gone","program":["not-there"]}]})"}};

void Touch(const fs::path &file) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << "x";
}

struct Game {
    explicit Game(const char *name) : install(fs::temp_directory_path() / "infinity-tests" / name), catalog(kFiles) {
        REQUIRE_MESSAGE(catalog.Errors().empty(), catalog.Errors().front());
        fs::remove_all(install);
        for (const char *file : {"g.exe", kTool, kOther}) Touch(install / file);
        std::ofstream(install / "recomplauncher.json", std::ios::binary) << kFiles.front().recomplauncher_json;
        facts = InspectInstall(catalog, install);
        REQUIRE(facts.game);
    }
    fs::path install;
    BuiltInCatalog catalog;
    InstallFacts facts;
};

LaunchContext Meeting(Meet meet, std::string address = {}) {
    LaunchContext c;
    c.meet = meet, c.address = std::move(address);
    return c;
}

// An adapter of Infinity's servers, which such a start must not ask.
class Asked final : public ILaunchAdapter {
  public:
    bool Applies(const InstallFacts &, const LaunchContext &, std::string *) const override { return true; }
    std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &, std::string *error) override {
        ++starts;
        return AdapterStart{*BuildStartCommand(facts, context, error), {}, {}, {}};
    }
    void BeforeStart(const InstallFacts &) override { ++before; }
    int starts = 0, before = 0;
};

// A program that prints, and ends with a code, or runs until it is stopped.
class Programs final : public system::IProcessLauncher {
  public:
    struct Run final : system::IProcess {
        Run(std::optional<int> with, std::atomic<bool> &stopped) : code(with), stopped_(stopped) {}
        int64_t Pid() const override { return 1; }
        std::optional<int> ExitCode() override { return Wait(0); }
        std::optional<int> Wait(int) override {
            if (!code) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return stopped_ ? std::optional(9) : code;
        }
        void Stop(bool) override { stopped_ = true; }
        std::optional<int> code;
        std::atomic<bool> &stopped_;
    };
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &given, LineHandler on_line, std::string *error) override {
        if (missing) {
            if (error) *error = "not found";
            return nullptr;
        }
        spec = given, stopped = false;
        for (const std::string &line : prints)
            if (on_line) on_line(line);
        return std::make_unique<Run>(code, stopped);
    }
    system::ProcessSpec spec;
    std::vector<std::string> prints;
    std::optional<int> code = 0;
    std::atomic<bool> stopped{false};
    bool missing = false;
};

template <class Fn> bool Until(Fn done) {
    for (int i = 0; i < 5000 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return done();
}

} // namespace

TEST_CASE("meeting without a server: what the player types is an address, a code or nothing") {
    CHECK(ConnectAddress("203.0.113.7:39420") == "203.0.113.7:39420");
    CHECK(ConnectAddress(" 5zq9p rk1y8\n") == "5zq9prk1y8");
    CHECK(ConnectAddress("[2001:db8::1]:39420") == "[2001:db8::1]:39420");
    CHECK(ConnectAddress("my-pc.example.com") == "my-pc.example.com");
    for (const char *none : {"", "   ", "--config=x", "a;b", "a\"b", "{install}", "a/b", "$(x)", "é"}) CHECK_MESSAGE(ConnectAddress(none).empty(), none);
    CHECK(ConnectAddress(std::string(101, 'a')).empty());
}

TEST_CASE("meeting without a server: the start says so, and asks no server") {
    Game game("connect");
    std::string error;
    auto spec = BuildStartCommand(game.facts, {}, &error);
    REQUIRE(spec);
    CHECK((spec->env.at("PLAY") == "off" && spec->args == std::vector<std::string>{"--online"}));
    spec = BuildStartCommand(game.facts, Meeting(Meet::Host), &error);
    REQUIRE(spec);
    CHECK((spec->env.at("PLAY") == "host" && spec->args == std::vector<std::string>{"--online"}));
    spec = BuildStartCommand(game.facts, Meeting(Meet::Join, "203.0.113.7:39420"), &error);
    REQUIRE(spec);
    CHECK((spec->env.at("PLAY") == "203.0.113.7:39420" && spec->args == std::vector<std::string>{"--online", "--to", "203.0.113.7:39420"}));
    CHECK_FALSE(BuildStartCommand(game.facts, Meeting(Meet::Join), &error));
    CHECK_FALSE(BuildStartCommand(game.facts, Meeting(Meet::Join, "a b"), &error));
    GameDescriptor none = *game.facts.game;
    none.infinity.connect.reset();
    InstallFacts without = game.facts;
    without.game = &none;
    CHECK_FALSE(BuildStartCommand(without, Meeting(Meet::Host), &error));

    LaunchAdapters adapters;
    auto owned = std::make_unique<Asked>();
    Asked &asked = *owned;
    adapters.Add("its-own", std::move(owned));
    Programs programs;
    PlaySession play(programs);
    play.UseAdapters(adapters);
    const auto run = [&](const LaunchContext &context) {
        REQUIRE(play.Play(game.facts, context, nullptr, {}));
        REQUIRE(Until([&] { return play.Snapshot().phase == PlaySnapshot::Phase::Ended; }));
    };
    run(Meeting(Meet::Host));
    CHECK((asked.starts == 0 && asked.before == 1 && programs.spec.env.at("PLAY") == "host"));
    run({});
    CHECK(asked.starts == 1);
}

TEST_CASE("a game's tasks: those this computer runs, as the player chose") {
    Game game("tasks");
    const auto here = TasksHere(game.facts);
    REQUIRE(here.size() == 2); // not the one whose program is missing
    CHECK((here[0].task->id == "faces" && platform::ToUtf8(here[0].program.filename()) == fs::path(kTool).filename().string()));
    std::string error;
    auto spec = BuildTaskCommand(game.facts, "faces", "pc", {}, &error);
    REQUIRE(spec);
    REQUIRE(spec->args.size() == 1);
    CHECK((platform::FromUtf8(spec->args[0]) == game.install / "faces.py" && spec->env.at("UTF") == "1" && spec->capture_output));
    CHECK(platform::FromUtf8(spec->cwd) == game.install);
    const fs::path file = game.install / platform::FromUtf8("a & {install} ミー.dat"); // a name is a name
    CHECK_FALSE(BuildTaskCommand(game.facts, "faces", "file", file, &error));
    Touch(file);
    spec = BuildTaskCommand(game.facts, "faces", "file", file, &error);
    REQUIRE(spec);
    CHECK(spec->args.back() == "--file=" + platform::ToUtf8(file));
    CHECK_FALSE(BuildTaskCommand(game.facts, "faces", "", {}, &error));
    CHECK_FALSE(BuildTaskCommand(game.facts, "faces", "other", {}, &error));
    CHECK_FALSE(BuildTaskCommand(game.facts, "gone", "", {}, &error));
    CHECK(BuildTaskCommand(game.facts, "plain", "", {}, &error));
}

TEST_CASE("a game's task runs, says what it did, and can be stopped") {
    using Phase = TaskSnapshot::Phase;
    CHECK(ShownLine("  \x1b[32madded\x1b[0m 'ミー'\t") == "added 'ミー'");
    CHECK(ShownLine("caf\xe9 \xff") == "caf? ?");
    CHECK(ShownLine("\x1b[") == "");
    Programs programs;
    TaskJob job(programs);
    const auto ended = [&] { return job.Snapshot().phase != Phase::Running; };
    for (int i = 0; i < 50; ++i) programs.prints.push_back("line " + std::to_string(i));
    programs.prints.push_back("");
    REQUIRE(job.Start({}, "g", "faces"));
    REQUIRE(Until(ended));
    TaskSnapshot now = job.Snapshot();
    CHECK((now.phase == Phase::Done && now.said.size() == 40 && now.said.back() == "line 49" && now.game_id == "g" && now.task_id == "faces"));
    programs.prints = {"no such file"}, programs.code = 1;
    REQUIRE(job.Start({}, "g", "faces"));
    REQUIRE(Until(ended));
    now = job.Snapshot();
    CHECK((now.phase == Phase::Failed && now.exit_code == 1 && now.said == std::vector<std::string>{"no such file"}));
    programs.code.reset();
    REQUIRE(job.Start({}, "g", "faces"));
    CHECK_FALSE(job.Start({}, "g", "faces")); // one at a time
    job.Stop();
    REQUIRE(Until(ended));
    CHECK((job.Snapshot().phase == Phase::Stopped && programs.stopped));
    programs.missing = true;
    REQUIRE(job.Start({}, "g", "faces"));
    REQUIRE(Until(ended));
    CHECK((job.Snapshot().phase == Phase::Failed && job.Snapshot().error == "not found"));
}
