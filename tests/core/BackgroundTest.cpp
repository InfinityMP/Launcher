#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/games/PlayedGames.h"
#include "core/platform/AutoStart.h"
#include "core/platform/OneLauncher.h"

using namespace infinity::core;
namespace fs = std::filesystem;

namespace {
struct Memory final : settings::ISettings {
    std::map<std::string, std::string, std::less<>> values;
    std::string Get(std::string_view key) const override {
        const auto it = values.find(key);
        return it == values.end() ? std::string() : it->second;
    }
    void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
};
} // namespace

TEST_CASE("home: the last played game first, and those never played after them as they were") {
    using Phase = games::PlaySnapshot::Phase;
    Memory settings;
    games::PlayedGames played(settings);
    std::vector<std::string> shelf = {"a", "b", "c", "d"};
    const auto order = [&] {
        auto now = shelf;
        played.Sort(now, [](const std::string &id) { return id; });
        std::string out;
        for (const std::string &id : now) out += id;
        return out;
    };
    CHECK(order() == "abcd");
    games::PlaySnapshot session;
    session.game_id = "c", session.phase = Phase::Preparing;
    played.Watch(session, 100);
    CHECK(order() == "abcd"); // waiting for a seat is not playing
    session.phase = Phase::Failed;
    played.Watch(session, 100);
    CHECK(order() == "abcd");
    session.phase = Phase::Running;
    played.Watch(session, 100);
    played.Watch(session, 200); // looked at again while it runs
    CHECK(played.Last("c") == 100);
    session.phase = Phase::Ended;
    played.Watch(session, 300);
    CHECK(order() == "cabd");
    session.game_id = "d", session.phase = Phase::Running;
    played.Watch(session, 400);
    CHECK(order() == "dcab");
    settings.values["played.a"] = "not a time";
    CHECK(order() == "dcab");
}

TEST_CASE("start with the system: the command as each system reads it back") {
    CHECK(platform::RunKeyCommand("C:\\Infinity Launcher\\l.exe", {"--tray"}) == "\"C:\\Infinity Launcher\\l.exe\" --tray");
    CHECK(platform::RunKeyCommand("C:\\l.exe", {"--data-folder", "D:\\my data\\"}) == "\"C:\\l.exe\" --data-folder \"D:\\my data\\\\\"");
    CHECK(platform::DesktopExec("/opt/a b/l", {"--tray"}) == "\"/opt/a b/l\" \"--tray\"");
    CHECK(platform::DesktopExec("/opt/100%/$x", {}) == "\"/opt/100%%/\\\\$x\"");
    CHECK(platform::AutostartFile("\"/l\"", "Infinity Launcher").find("\nExec=\"/l\"\n") != std::string::npos);
#ifdef _WIN32
    CHECK(platform::ProgramOfCommand(platform::RunKeyCommand("C:\\Infinity Launcher\\l.exe", {"--tray"})) == "C:\\Infinity Launcher\\l.exe");
#else
    for (const char *program : {"/opt/a b/l", "/opt/100%/$x`y\"z\\w"}) CHECK(platform::ProgramOfCommand(platform::DesktopExec(program, {"--tray"})) == program);
#endif
    CHECK(platform::ProgramOfCommand("/usr/bin/l --tray") == "/usr/bin/l");
}

TEST_CASE("one launcher: the second over the same data calls the first, and may stay once it is gone") {
    const fs::path data = fs::temp_directory_path() / "infinity-tests" / "one-launcher", other = data / "other";
    fs::remove_all(data);
    fs::create_directories(other);
    auto first = std::make_unique<platform::OneLauncher>(data);
    CHECK(first->First());
    CHECK_FALSE(first->Called());
    CHECK(platform::OneLauncher(other).First());
    {
        platform::OneLauncher second(data);
        CHECK_FALSE(second.First());
        CHECK_FALSE(second.Called());
        std::atomic<bool> done{false};
        int called = 0;
        std::thread window([&] {
            while (!done) {
                if (first->Called()) ++called;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        CHECK(second.CallTheOther());
        done = true;
        window.join();
        CHECK(called >= 1);
    }
    first.reset();
    CHECK(platform::OneLauncher(data).First());
}