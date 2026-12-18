#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace infinity::core::games {

// One game's folder going to the new library.
struct LibraryMoveItem {
    std::string game_id;
    std::filesystem::path from, to;
};

struct LibraryMoveSnapshot {
    enum class Phase { Idle, Moving, Done, Failed };
    Phase phase = Phase::Idle;
    std::string game;                    // the game being moved (its id)
    int game_index = 0, games = 0;       // which of how many
    uint64_t done = 0, total = 0;        // bytes of them all
    std::string error;                   // Failed: why (the game named in game)
    std::filesystem::path to;            // the new library
    double Progress() const { return total ? static_cast<double>(done) / static_cast<double>(total) : 0; }
};

// Moves a library's games, one after another, on its own thread (as Steam moves a library to another drive): each
// with config::MoveWhole (the same disk: at once; another: copied whole, then the original removed). It stops at the
// first that fails; those moved before it stay moved.
class LibraryMoveJob {
  public:
    LibraryMoveJob() = default;
    ~LibraryMoveJob();
    LibraryMoveJob(const LibraryMoveJob &) = delete;
    LibraryMoveJob &operator=(const LibraryMoveJob &) = delete;

    // false while one runs.
    bool Start(std::vector<LibraryMoveItem> items, std::filesystem::path to, uint64_t total_bytes);
    LibraryMoveSnapshot Snapshot() const;
    // The games moved since this was last asked (their new folder is to): each given once.
    std::vector<LibraryMoveItem> TakeMoved();

  private:
    void Run(std::vector<LibraryMoveItem> items);

    mutable std::mutex mutex_;
    LibraryMoveSnapshot snapshot_;
    std::vector<LibraryMoveItem> moved_;
    std::thread thread_;
};

} // namespace infinity::core::games