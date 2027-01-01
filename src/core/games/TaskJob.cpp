#include "core/games/TaskJob.h"

#include <utility>

#include "core/log/Log.h"
#include "core/online/Untrusted.h"

namespace infinity::core::games {

namespace {

constexpr size_t kLines = 40, kLine = 300;

// The bytes of the character at `at`, 0 when they are none.
size_t CharacterAt(const std::string &s, size_t at) {
    const auto c = static_cast<unsigned char>(s[at]);
    const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    if (!n || at + n > s.size()) return 0;
    for (size_t i = 1; i < n; ++i)
        if ((static_cast<unsigned char>(s[at + i]) & 0xC0) != 0x80) return 0;
    return n;
}

} // namespace

std::string ShownLine(const std::string &line) {
    std::string out;
    for (size_t i = 0; i < line.size();) {
        if (line[i] == '\x1b' && i + 1 < line.size() && line[i + 1] == '[') { // a colour
            for (i += 2; i < line.size() && !(line[i] >= '@' && line[i] <= '~');) ++i;
            ++i;
            continue;
        }
        const size_t n = CharacterAt(line, i);
        if (n) out.append(line, i, n);
        else out += '?';
        i += n ? n : 1;
    }
    return online::CleanText(std::move(out), kLine);
}

TaskJob::~TaskJob() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

bool TaskJob::Start(system::ProcessSpec spec, std::string game_id, std::string task_id) {
    {
        const std::lock_guard lock(mutex_);
        if (state_.phase == TaskSnapshot::Phase::Running) return false;
        state_ = TaskSnapshot{};
        state_.phase = TaskSnapshot::Phase::Running;
        state_.game_id = std::move(game_id), state_.task_id = std::move(task_id);
    }
    if (worker_.joinable()) worker_.join();
    stop_ = false;
    worker_ = std::thread([this, spec = std::move(spec)] { Run(spec); });
    return true;
}

TaskSnapshot TaskJob::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return state_;
}

void TaskJob::Run(const system::ProcessSpec &spec) {
    log::Info("task: {}", spec.program);
    std::string error;
    auto process = processes_.Start(spec, [this](const std::string &line) {
        const std::string shown = ShownLine(line);
        log::Debug("task: {}", shown);
        if (shown.empty()) return;
        const std::lock_guard lock(mutex_);
        if (state_.said.size() == kLines) state_.said.erase(state_.said.begin());
        state_.said.push_back(shown);
    }, &error);
    std::optional<int> code;
    bool stopped = false;
    while (process && !(code = process->Wait(100))) {
        if (!stop_) continue;
        stopped = true;
        process->Stop(true);
        code = process->Wait(5000);
        break;
    }
    const bool started = process != nullptr;
    process.reset(); // its output read to the end
    log::Info("task: ended with {}", code.value_or(-1));
    const std::lock_guard lock(mutex_);
    state_.exit_code = code.value_or(-1);
    state_.error = started ? "" : error;
    state_.phase = stopped ? TaskSnapshot::Phase::Stopped : started && code == 0 ? TaskSnapshot::Phase::Done : TaskSnapshot::Phase::Failed;
}

} // namespace infinity::core::games
