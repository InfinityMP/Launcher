#include "core/online/GameCommunity.h"

#include <vector>

namespace infinity::core::online {

namespace {

constexpr auto kLobbiesEvery = std::chrono::seconds(20);
constexpr auto kBoardEvery = std::chrono::minutes(5);
constexpr auto kAskedLately = std::chrono::seconds(30); // a page that stopped asking: left to rest

} // namespace

PortalCommunity::PortalCommunity(IPortalApi &api) : api_(api) { worker_ = std::thread([this] { Work(); }); }

PortalCommunity::~PortalCommunity() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

CommunitySnapshot PortalCommunity::Snapshot(const std::string &game, const std::string &scope) {
    std::lock_guard lock(mutex_);
    Entry &e = games_[game];
    bool now = e.asked == Clock::time_point{};
    if (scope != e.scope) e.scope = scope, e.board_done = false, now = true;
    e.asked = Clock::now();
    if (now) wake_.notify_all();
    return e.snap;
}

void PortalCommunity::Work() {
    for (;;) {
        std::vector<std::pair<std::string, bool>> due; // (game, the board too)
        std::vector<std::string> scopes;
        std::vector<std::string> lobbies_due;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_; });
            if (stop_) return;
            const auto now = Clock::now();
            for (auto &[game, e] : games_) {
                if (now - e.asked > kAskedLately) continue;
                const bool board = !e.board_done || now - e.board_at > kBoardEvery;
                const bool lobbies = !e.lobbies_done || now - e.lobbies_at > kLobbiesEvery;
                if (board || lobbies) due.emplace_back(game, board), lobbies_due.push_back(lobbies ? game : ""), scopes.push_back(e.scope);
            }
        }
        for (size_t i = 0; i < due.size(); ++i) {
            const std::string &game = due[i].first;
            std::optional<PortalResult<Leaderboard>> board;
            std::optional<PortalResult<Lobbies>> lobbies;
            if (due[i].second) board = api_.Board(game, scopes[i], 1);
            if (!lobbies_due[i].empty()) lobbies = api_.LiveLobbies(game);
            std::lock_guard lock(mutex_);
            if (stop_) return;
            Entry &e = games_[game];
            const auto now = Clock::now();
            std::string error;
            if (board && scopes[i] == e.scope) { // else another one was asked for meanwhile: that one comes next
                e.board_done = true, e.board_at = now;
                if (board->value) e.snap.board = std::move(board->value);
                else if (board->status != 404) {
                    error = board->error.empty() ? "offline" : board->error;
                    e.board_at = now - kBoardEvery + std::chrono::seconds(15); // again soon
                }
            }
            if (lobbies) {
                e.lobbies_done = true, e.lobbies_at = now;
                if (lobbies->value) e.snap.lobbies = std::move(lobbies->value);
                else if (lobbies->status != 404) error = lobbies->error.empty() ? "offline" : lobbies->error;
            }
            e.snap.loading = false;
            e.snap.error = error;
            ++e.snap.revision;
        }
    }
}

} // namespace infinity::core::online