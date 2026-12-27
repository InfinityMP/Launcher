#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/games/PlaySession.h"
#include "core/settings/Settings.h"

namespace infinity::core::games {

// When each game was last played here: kept in settings as "played.<game id>", the seconds since 1970 of its last start.
class PlayedGames {
  public:
    explicit PlayedGames(settings::ISettings &settings) : settings_(settings) {}

    // 0: never, or not since the launcher keeps it.
    int64_t Last(const std::string &game) const {
        const std::string kept = settings_.Get("played." + game);
        int64_t at = 0;
        std::from_chars(kept.data(), kept.data() + kept.size(), at);
        return std::max<int64_t>(at, 0);
    }
    // What the play session says, looked at again and again: a game that runs is noted once a start. One that did not get
    // to run is not played.
    void Watch(const PlaySnapshot &session, int64_t now) {
        if (session.phase != PlaySnapshot::Phase::Running) return void(noted_.clear());
        if (noted_ == session.game_id) return;
        noted_ = session.game_id;
        settings_.Set("played." + noted_, std::to_string(now));
    }

    // The games in the order Home shows them: the last played first; those never played after them, as they were.
    template <class Game, class IdOf> void Sort(std::vector<Game> &games, IdOf &&id_of) const {
        std::vector<std::pair<int64_t, Game>> by;
        for (Game &g : games) by.emplace_back(Last(id_of(g)), std::move(g));
        std::stable_sort(by.begin(), by.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        for (size_t i = 0; i < by.size(); ++i) games[i] = std::move(by[i].second);
    }

  private:
    settings::ISettings &settings_;
    std::string noted_; // the game that runs, noted already
};

} // namespace infinity::core::games
