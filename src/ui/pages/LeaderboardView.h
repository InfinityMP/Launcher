#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/GameCommunity.h"
#include "ui/nav/Pictures.h"

namespace kit {
class Ui;
}

namespace infinity::ui {

class GameCommunityView;

// The game page's leaderboard tab, in two columns: the board of the category shown at the left, the categories to pick
// from at the right (they stay in sight while a long board scrolls). The global board is the one every game of the
// network has; a game whose network keeps its track records (InfinityProfile::track_records) has a board of them, every
// track with its best time and who holds it; the season, the championships and the events are still to come.
class LeaderboardView {
  public:
    LeaderboardView(GameCommunityView &global, core::online::IGameCommunity &community, IRemotePictures &pictures, const core::i18n::ITextCatalog &text)
        : global_(global), community_(community), pictures_(pictures), text_(text) {}

    // Draws from x0 to x1 with its top at y; its height. scope: the global board's own (a ranked game's mode).
    float Draw(kit::Ui &ui, const core::games::InfinityProfile &game, const core::online::CommunitySnapshot &c, uint32_t accent, std::string *scope,
               float x0, float y, float x1);
    void Reset() { category_.clear(); } // another game: its global board

    std::function<void(const std::string &gamertag)> on_player; // opens a record holder's profile

  private:
    struct Category {
        std::string id, icon, label; // label: a text's key
        bool soon = false;
    };
    static std::vector<Category> Categories(const core::games::InfinityProfile &game);
    float Picker(kit::Ui &ui, const std::vector<Category> &categories, const std::string &shown, uint32_t accent, float x0, float y, float x1);
    float Soon(kit::Ui &ui, const std::string &icon, const std::string &label, uint32_t accent, float x0, float y, float x1);
    float Tracks(kit::Ui &ui, const core::games::InfinityProfile &game, const std::string &me, uint32_t accent, float x0, float y, float x1);
    float Track(kit::Ui &ui, const core::online::TrackRecord &t, size_t index, bool mine, uint32_t accent, float x0, float y, float x1);
    float Message(kit::Ui &ui, const std::string &text, float x0, float y, float x1);

    GameCommunityView &global_;
    core::online::IGameCommunity &community_;
    IRemotePictures &pictures_;
    const core::i18n::ITextCatalog &text_;
    std::string category_; // the one shown ("" the first)
};

} // namespace infinity::ui