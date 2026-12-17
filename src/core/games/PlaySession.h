#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GameCommands.h"
#include "core/system/Process.h"
#include "core/system/Runner.h"

namespace infinity::core::games {

struct PlaySnapshot {
    enum class Phase { Idle, Preparing, Running, Ended, Failed };
    Phase phase = Phase::Idle;
    std::string game_id;
    int exit_code = 0;
    bool crashed = false;          // an exit the manifest does not call normal
    std::string message;           // the manifest's words for the exit code, or why it did not start
    std::string fatal_line;        // the last log line starting with the fatal prefix, when one is found
    uint64_t revision = 0;
};

// Plays one game at a time: what runs before it (Star Fox's shader precompile), then the game, through its runner,
// and how it ended. Every call returns at once.
class PlaySession {
  public:
    explicit PlaySession(system::IProcessLauncher &processes);
    ~PlaySession();
    PlaySession(const PlaySession &) = delete;
    PlaySession &operator=(const PlaySession &) = delete;

    // false when a game is running already.
    bool Play(const InstallFacts &facts, const LaunchContext &context, const system::IRunner *runner, std::string prefix);
    PlaySnapshot Snapshot() const;
    void Stop(); // asks the game to close (its window), as the player would

  private:
    void Run(InstallFacts facts, LaunchContext context, const system::IRunner *runner, std::string prefix);
    void Set(const std::function<void(PlaySnapshot &)> &change);

    system::IProcessLauncher &processes_;
    mutable std::mutex mutex_;
    PlaySnapshot state_;
    std::unique_ptr<system::IProcess> process_;
    std::thread worker_;
};

} // namespace infinity::core::games
