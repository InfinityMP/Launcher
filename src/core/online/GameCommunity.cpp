#include "core/online/GameCommunity.h"

#include <vector>

namespace infinity::core::online {

namespace {

constexpr auto kLobbiesEvery = std::chrono::seconds(20);
constexpr auto kRetry = std::chrono::seconds(15);       // a board that did not come
constexpr auto kAskedLately = std::chrono::seconds(30); // a page that stopped asking: left to rest; asking again opens it anew
// The boards change at most once an hour (every game server's stats are exported hourly): each is fetched when the page
// that shows it opens, and not again while it stays open.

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
    bool now = e.asked == Clock::time_point{} || Clock::now() - e.asked > kAskedLately; // the page opens
    if (now) e.board_done = false, e.board_at = {};
    if (scope != e.scope) e.scope = scope, e.board_done = false, e.board_at = {}, now = true;
    e.asked = Clock::now();
    if (now) wake_.notify_all();
    return e.snap;
}

TracksSnapshot PortalCommunity::Tracks(const std::string &game) {
    std::lock_guard lock(mutex_);
    const auto [it, added] = tracks_.try_emplace(game);
    const bool opens = added || Clock::now() - it->second.asked > kAskedLately;
    if (opens) it->second.due = {};
    it->second.asked = Clock::now();
    if (opens) wake_.notify_all();
    return it->second.snap;
}

void PortalCommunity::FetchTracks(const std::string &game) {
    PortalResult<TrackBoard> r = api_.Tracks(game);
    std::lock_guard lock(mutex_);
    TracksEntry &e = tracks_[game];
    using State = TracksSnapshot::State;
    const bool failed = !r.value && r.status != 200 && r.status != 404;
    e.due = failed ? Clock::now() + kRetry : Clock::time_point::max(); // until the page opens again
    if (r.value) e.snap = {State::Ready, std::move(*r.value)};
    else if (!failed) e.snap = {State::Soon, {}};
    else if (e.snap.state != State::Ready) e.snap.state = State::Offline; // the last ones stay
}

void PortalCommunity::Work() {
    for (;;) {
        std::vector<std::pair<std::string, bool>> due; // (game, the board too)
        std::vector<std::string> scopes;
        std::vector<std::string> lobbies_due, tracks_due;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_; });
            if (stop_) return;
            const auto now = Clock::now();
            for (auto &[game, e] : games_) {
                if (now - e.asked > kAskedLately) continue;
                const bool board = !e.board_done && e.scope != kNoBoard && now >= e.board_at;
                const bool lobbies = !e.lobbies_done || now - e.lobbies_at > kLobbiesEvery;
                if (board || lobbies) due.emplace_back(game, board), lobbies_due.push_back(lobbies ? game : ""), scopes.push_back(e.scope);
            }
            for (const auto &[game, e] : tracks_)
                if (now - e.asked <= kAskedLately && now >= e.due) tracks_due.push_back(game);
        }
        for (const std::string &game : tracks_due) FetchTracks(game);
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
                    e.board_done = false, e.board_at = now + kRetry; // again soon
                }
            }
            if (lobbies) {
                e.lobbies_done = true, e.lobbies_at = now;
                e.snap.no_lobbies = !lobbies->value && lobbies->status == 404;
                if (lobbies->value) e.snap.lobbies = std::move(lobbies->value);
                else if (!e.snap.no_lobbies) error = lobbies->error.empty() ? "offline" : lobbies->error;
            }
            e.snap.loading = false;
            e.snap.error = error;
            ++e.snap.revision;
        }
    }
}

} // namespace infinity::core::online