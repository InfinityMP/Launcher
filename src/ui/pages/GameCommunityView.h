#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/PlayPlaces.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/GameCommunity.h"
#include "core/online/ServerChoice.h"
#include "core/online/ServerDirectory.h"
#include "ui/nav/Pictures.h"

namespace kit {
class Ui;
struct Art;
}

namespace infinity::ui {

// The game page's community tabs, drawn from the portal and the Beholder: the live lobbies (cards with their seats,
// course and players), the leaderboard (a ranked game's boards, the podium, the places after it and the player's
// own) and the servers (automatic or one the player picks). Each draws at x0..x1 from y and answers its height.
class GameCommunityView {
  public:
    GameCommunityView(IRemotePictures &pictures, core::online::IServerDirectory &servers, core::online::IServerChoice &choice,
                      const core::i18n::ITextCatalog &text);

    // infinitys: the game plays on a server of Infinity's, whose lobbies these are (OnInfinitys); else the tab says so.
    float Lobbies(kit::Ui &ui, const core::online::CommunitySnapshot &c, bool infinitys, uint32_t accent, float x0, float y, float x1);
    // scope: the board shown (a ranked game's mode, or one of the game's own with its period), changed when the player
    // picks another
    float Board(kit::Ui &ui, const core::online::CommunitySnapshot &c, uint32_t accent, std::string *scope, float x0, float y, float x1);
    // places: where else the game plays (none: only on the servers listed); on_place: the player went to one ("": a listed server).
    float Servers(kit::Ui &ui, const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places,
                  const std::function<void(const std::string &)> &on_place, bool enabled, uint32_t accent, float x0, float y, float x1);
    // the name of the server the game plays on now ("" none known)
    std::string ServerInUse(const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places) const;
    // That server is Infinity's own: not a place elsewhere, nor a community's server.
    bool OnInfinitys(const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places) const;

    // Opens a player's profile. Set: the leaderboard's players are buttons, and a lobby's card lists its players to pick
    // one; unset: they only read.
    std::function<void(const std::string &gamertag)> on_player;
    // A lobby that is a player's own room: why it cannot be joined (RoomProblem's words), and going into it.
    std::function<std::string(const core::online::Lobby &)> room_problem;
    std::function<void(const core::online::Lobby &)> on_join;

  private:
    float LobbyCard(kit::Ui &ui, const core::online::Lobby &lobby, int n, uint32_t accent, float x0, float y, float x1, bool draw);
    float Podium(kit::Ui &ui, const core::online::Leaderboard &b, float x0, float y, float x1);
    float Place(kit::Ui &ui, const core::online::Leaderboard &b, const core::online::BoardRow &r, size_t n, bool mine, uint32_t accent, float x0,
                float y, float x1);
    float Modes(kit::Ui &ui, const core::online::Leaderboard &b, uint32_t accent, std::string *scope, float x0, float y, float x1);
    float OwnHead(kit::Ui &ui, const core::online::Leaderboard &b, uint32_t accent, std::string *scope, float x0, float y, float x1);
    // a line's name, what its score counts ("" nothing to say) and what stands under its name
    std::string Name(const core::online::BoardRow &r) const;
    std::string Unit(const core::online::Leaderboard &b) const;
    std::string Under(const core::online::Leaderboard &b, const core::online::BoardRow &r) const;
    float Empty(kit::Ui &ui, const std::string &text, float x0, float y, float x1);
    std::string Score(const core::online::Leaderboard &b, const core::online::BoardRow &r) const;
    kit::Art Face(const std::string &name, const std::string &avatar);

    IRemotePictures &pictures_;
    core::online::IServerDirectory &servers_;
    core::online::IServerChoice &choice_;
    const core::i18n::ITextCatalog &text_;
    std::vector<std::string> lobby_players_; // the lobby whose players' modal is open
    std::vector<std::string> boards_;        // the game's own leaderboards (their ids) in the modal that picks one
};

} // namespace infinity::ui
