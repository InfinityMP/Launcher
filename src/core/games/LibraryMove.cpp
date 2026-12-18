#include "core/games/LibraryMove.h"

#include "core/config/DataLocation.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

LibraryMoveJob::~LibraryMoveJob() {
    if (thread_.joinable()) thread_.join();
}

bool LibraryMoveJob::Start(std::vector<LibraryMoveItem> items, fs::path to, uint64_t total_bytes) {
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase == LibraryMoveSnapshot::Phase::Moving) return false;
        snapshot_ = LibraryMoveSnapshot();
        snapshot_.phase = LibraryMoveSnapshot::Phase::Moving;
        snapshot_.games = static_cast<int>(items.size());
        snapshot_.total = total_bytes;
        snapshot_.to = std::move(to);
    }
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this, items = std::move(items)]() mutable { Run(std::move(items)); });
    return true;
}

void LibraryMoveJob::Run(std::vector<LibraryMoveItem> items) {
    uint64_t before = 0; // the bytes of the games already moved
    for (size_t i = 0; i < items.size(); ++i) {
        const LibraryMoveItem &item = items[i];
        {
            std::lock_guard lock(mutex_);
            snapshot_.game = item.game_id, snapshot_.game_index = static_cast<int>(i) + 1;
        }
        log::Info("library: {} goes to {}", item.game_id, platform::ToUtf8(item.to));
        uint64_t this_one = 0;
        std::string error;
        const bool ok = config::MoveWhole(item.from, item.to, [&](const config::DataMoveProgress &p) {
            this_one = p.total;
            std::lock_guard lock(mutex_);
            snapshot_.done = before + p.done;
        }, &error);
        if (!ok) {
            log::Error("library: {} could not be moved: {}", item.game_id, error);
            std::lock_guard lock(mutex_);
            snapshot_.phase = LibraryMoveSnapshot::Phase::Failed;
            snapshot_.error = error;
            return;
        }
        before += this_one;
        std::lock_guard lock(mutex_);
        snapshot_.done = before;
        moved_.push_back(item);
    }
    std::lock_guard lock(mutex_);
    snapshot_.done = snapshot_.total;
    snapshot_.phase = LibraryMoveSnapshot::Phase::Done;
    log::Info("library: moved to {}", platform::ToUtf8(snapshot_.to));
}

LibraryMoveSnapshot LibraryMoveJob::Snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

std::vector<LibraryMoveItem> LibraryMoveJob::TakeMoved() {
    std::lock_guard lock(mutex_);
    std::vector<LibraryMoveItem> out;
    out.swap(moved_);
    return out;
}

} // namespace infinity::core::games