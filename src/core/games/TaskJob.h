#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/system/Process.h"

namespace infinity::core::games {

struct TaskSnapshot {
    enum class Phase { Idle, Running, Done, Failed, Stopped };
    Phase phase = Phase::Idle;
    std::string game_id, task_id;
    std::vector<std::string> said; // the last lines it printed
    std::string error;             // why it did not start
    int exit_code = 0;
};

// Runs a game's task (GameTask, BuildTaskCommand), one at a time. Every call returns at once; the launcher closing ends it.
class TaskJob {
  public:
    explicit TaskJob(system::IProcessLauncher &processes) : processes_(processes) {}
    ~TaskJob();
    TaskJob(const TaskJob &) = delete;
    TaskJob &operator=(const TaskJob &) = delete;

    bool Start(system::ProcessSpec spec, std::string game_id, std::string task_id); // false: one runs
    void Stop() { stop_ = true; }
    TaskSnapshot Snapshot() const;

  private:
    void Run(const system::ProcessSpec &spec);

    system::IProcessLauncher &processes_;
    mutable std::mutex mutex_;
    TaskSnapshot state_;
    std::atomic<bool> stop_{false};
    std::thread worker_;
};

// A line of a program's output as it can be shown: its valid UTF-8, without control characters and colours, 300 bytes at most. Pure.
std::string ShownLine(const std::string &line);

} // namespace infinity::core::games
