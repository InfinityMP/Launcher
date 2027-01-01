#include "core/games/PlaySession.h"

#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <system_error>

#include "core/games/GameSettings.h"
#include "core/games/Placeholders.h"
#include "core/games/PlayPlaces.h"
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
    *gone_ = true;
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
        cancelled_ = false;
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
    if (state_.phase == Phase::Preparing) cancelled_ = true;
    if (process_) process_->Stop(false);
}

std::optional<AdapterStart> PlaySession::AdapterStartFor(const InstallFacts &facts, const LaunchContext &context, bool *failed) {
    *failed = false;
    ILaunchAdapter *adapter = adapters_ ? adapters_->Find(facts.game->infinity.launch_adapter) : nullptr;
    if (!adapter) return std::nullopt;
    std::string why;
    if (!adapter->Applies(facts, context, &why)) {
        log::Info("play: {} starts as its manifest says ({})", facts.game->Id(), why);
        return std::nullopt;
    }
    const AdapterProgress progress{[this](int position) { Set([&](PlaySnapshot &s) { s.in_line = position; }); }, cancelled_};
    Set([](PlaySnapshot &s) { s.in_line = 0; });
    std::string error;
    auto start = adapter->Prepare(facts, context, progress, &error);
    if (start) {
        Set([&](PlaySnapshot &s) { s.offline = start->offline; });
        return start;
    }
    *failed = true;
    log::Info("play: {} did not start: {}", facts.game->Id(), error);
    Set([&](PlaySnapshot &s) {
        s.in_line = -1;
        // stopping the wait is the player's choice, not a failure
        s.phase = error == "CANCELLED" ? Phase::Ended : Phase::Failed;
        s.message = error == "CANCELLED" ? std::string() : error;
    });
    return std::nullopt;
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
    if (ILaunchAdapter *adapter = adapters_ ? adapters_->Find(facts.game->infinity.launch_adapter) : nullptr; adapter && !context.front_end)
        adapter->BeforeStart(facts);
    // on a server that is not Infinity's, as the game's settings have it: nothing of the adapter's, which is for Infinity's
    std::optional<OtherServers::Server> elsewhere;
    const bool alone = context.meet != LaunchContext::Meet::Server; // its players meet by themselves: no server, whichever is picked
    if (servers_ && !context.front_end && context.with_mod && !alone)
        for (const PlayPlace &p : PlacesOf(facts))
            if (p.on) elsewhere = p.server;
    bool adapter_failed = false;
    std::optional<AdapterStart> adapted = elsewhere || alone ? std::nullopt : AdapterStartFor(facts, context, &adapter_failed);
    if (adapter_failed) return;
    auto spec = adapted ? std::optional<system::ProcessSpec>(adapted->spec) : BuildStartCommand(facts, context, &error);
    if (!spec) {
        Set([&](PlaySnapshot &s) {
            s.phase = Phase::Failed;
            s.message = error;
        });
        return;
    }
    OtherServersPlay::Start other;
    if (elsewhere) {
        other = servers_->Prepare(*spec, facts, *elsewhere);
        if (cancelled_) return Set([](PlaySnapshot &s) { s.phase = Phase::Ended; });
        Set([&](PlaySnapshot &s) { s.offline = other.offline; });
    }
    // an adapter's program says when the start went through; until then what it was handed goes back if it ends
    auto handed = std::make_shared<std::atomic<bool>>(!adapted || !adapted->started);
    auto last_line = std::make_shared<std::string>();
    auto last_mutex = std::make_shared<std::mutex>();
    system::IProcessLauncher::LineHandler on_line;
    if (adapted) {
        on_line = [handed, last_line, last_mutex, started = adapted->started](const std::string &line) {
            log::Debug("play: {}", line);
            if (!*handed && started && started(line)) *handed = true;
            const std::lock_guard lock(*last_mutex);
            if (!line.empty()) *last_line = line;
        };
    }
    log::Info("play: {} {}", facts.game->Id(), spec->program);
    auto process = processes_.Start(wrap(*spec), on_line, &error);
    if (!process) {
        if (adapted && adapted->abandon) adapted->abandon();
        Set([&](PlaySnapshot &s) {
            s.phase = Phase::Failed;
            s.in_line = -1;
            s.message = error;
        });
        return;
    }
    std::shared_ptr<system::IProcess> running = std::move(process);
    {
        const std::lock_guard lock(mutex_);
        process_ = running;
        state_.phase = Phase::Running;
        state_.in_line = -1;
        ++state_.revision;
    }
    const auto ended = std::make_shared<std::atomic<bool>>(false);
    const auto gone = gone_;
    if (other.keep && !*gone) other.keep([ended] { return !*ended; });
    int code = running->Wait(-1).value_or(-1);
    while (std::shared_ptr<system::IProcess> next = running->Restarted()) {
        log::Info("play: the game started itself again, as process {}", next->Pid());
        running = std::move(next);
        if (!*gone) {
            const std::lock_guard lock(mutex_);
            process_ = running;
        }
        code = running->Wait(-1).value_or(-1);
    }
    *ended = true;
    if (*gone) return; // the launcher closed while it played
    if (adapted && !*handed) {
        // it ended before the game started: what it was handed goes back, and what it said is why
        if (adapted->abandon) adapted->abandon();
        std::string said;
        {
            const std::lock_guard lock(*last_mutex);
            said = *last_line;
        }
        log::Info("play: {} did not start ({}): {}", facts.game->Id(), code, said);
        const std::lock_guard lock(mutex_);
        process_.reset();
        state_.phase = Phase::Failed;
        state_.exit_code = code;
        state_.message = said;
        ++state_.revision;
        return;
    }
    const bool normal = IsNormalExit(facts, code);
    log::Info("play: {} ended with {}", facts.game->Id(), code);
    const std::string fatal = normal ? std::string() : FatalLine(facts);
    const std::lock_guard lock(mutex_);
    process_.reset();
    state_.phase = Phase::Ended;
    state_.exit_code = code;
    state_.crashed = !normal;
    state_.wants_setup = WantsSetup(facts, code);
    if (state_.wants_setup) log::Info("play: {} asks to be set up again", facts.game->Id());
    state_.message = ExitMessage(facts, code);
    state_.fatal_line = fatal;
    ++state_.revision;
}

} // namespace infinity::core::games
