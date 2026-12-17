#include "core/games/PlaySession.h"

#include <fstream>
#include <functional>
#include <system_error>

#include "core/games/GameSettings.h"
#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;
using Phase = PlaySnapshot::Phase;

namespace {

// The newest .log of the manifest's logs folder, and its last line starting with "FATAL:" (what the game said
// before it stopped), as Recomp Launcher sends the newest log with a crash report.
std::string FatalLine(const InstallFacts &facts) {
    const auto it = facts.Manifest().folders.find("logs");
    if (it == facts.Manifest().folders.end()) return {};
    const Placeholders places = facts.Places();
    std::error_code ec;
    fs::path newest;
    fs::file_time_type newest_time{};
    for (const std::string &dir : it->second) {
        for (const auto &entry : fs::directory_iterator(places.Path(dir), ec)) {
            if (entry.path().extension() != ".log") continue;
            const auto t = entry.last_write_time(ec);
            if (newest.empty() || t > newest_time) newest = entry.path(), newest_time = t;
        }
    }
    if (newest.empty()) return {};
    std::ifstream in(newest, std::ios::binary);
    std::string line, fatal;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find("FATAL:") != std::string::npos) fatal = line;
    }
    return fatal;
}

} // namespace

PlaySession::PlaySession(system::IProcessLauncher &processes) : processes_(processes) {}

PlaySession::~PlaySession() {
    // the game goes on when the launcher closes: only the watcher thread ends
    if (worker_.joinable()) worker_.detach();
}

void PlaySession::Set(const std::function<void(PlaySnapshot &)> &change) {
    const std::lock_guard lock(mutex_);
    change(state_);
    ++state_.revision;
}

bool PlaySession::Play(const InstallFacts &facts, const LaunchContext &context, const system::IRunner *runner, std::string prefix) {
    {
        const std::lock_guard lock(mutex_);
        if (state_.phase == Phase::Preparing || state_.phase == Phase::Running) return false;
        const uint64_t revision = state_.revision + 1;
        state_ = PlaySnapshot{};
        state_.phase = Phase::Preparing;
        state_.game_id = facts.game->Id();
        state_.revision = revision;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this, facts, context, runner, prefix = std::move(prefix)] { Run(facts, context, runner, prefix); });
    return true;
}

PlaySnapshot PlaySession::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return state_;
}

void PlaySession::Stop() {
    const std::lock_guard lock(mutex_);
    if (process_) process_->Stop(false);
}

void PlaySession::Run(InstallFacts facts, LaunchContext context, const system::IRunner *runner, std::string prefix) {
    auto wrap = [&](system::ProcessSpec spec) { return runner ? runner->Wrap(spec, prefix) : spec; };
    std::string error;
    if (!ApplyConfigRules(facts, &error)) log::Warning("play: {}", error); // as Recomp Launcher does; the game still starts
    error.clear();
    if (auto before = BuildBeforeStartCommand(facts, context)) {
        log::Info("play: before {}: {}", facts.game->Id(), before->program);
        auto p = processes_.Start(wrap(*before), [](const std::string &line) { log::Debug("before: {}", line); }, &error);
        const auto code = p ? p->Wait(-1) : std::nullopt;
        if (!code || *code != 0) {
            Set([&](PlaySnapshot &s) {
                s.phase = Phase::Failed;
                s.exit_code = code.value_or(-1);
                s.message = error.empty() ? "the game's preparation ended with code " + std::to_string(code.value_or(-1)) : error;
            });
            return;
        }
    }
    auto spec = BuildStartCommand(facts, context, &error);
    if (!spec) {
        Set([&](PlaySnapshot &s) {
            s.phase = Phase::Failed;
            s.message = error;
        });
        return;
    }
    log::Info("play: {} {}", facts.game->Id(), spec->program);
    auto process = processes_.Start(wrap(*spec), {}, &error);
    if (!process) {
        Set([&](PlaySnapshot &s) {
            s.phase = Phase::Failed;
            s.message = error;
        });
        return;
    }
    system::IProcess *running = process.get();
    {
        const std::lock_guard lock(mutex_);
        process_ = std::move(process);
        state_.phase = Phase::Running;
        ++state_.revision;
    }
    const int code = running->Wait(-1).value_or(-1);
    const bool normal = IsNormalExit(facts, code);
    log::Info("play: {} ended with {}", facts.game->Id(), code);
    const std::string fatal = normal ? std::string() : FatalLine(facts);
    const std::lock_guard lock(mutex_);
    process_.reset();
    state_.phase = Phase::Ended;
    state_.exit_code = code;
    state_.crashed = !normal;
    state_.message = ExitMessage(facts, code);
    state_.fatal_line = fatal;
    ++state_.revision;
}

} // namespace infinity::core::games
