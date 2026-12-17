#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/GameCommunity.h"
#include "core/online/ServerChoice.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GameCommunityView.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// One game, as a game client shows it: its picture across the page with its logo, a bar with the one thing to do next
// in the game's colour (Play, Set up, Update, Stop; the setup's progress beside it while it runs), what is known of it
// and its other actions; then tabs: an overview (what it takes to play, the player's place, who is online), the live
// lobbies, the leaderboard and the servers. LB / RB move between the tabs.
class GamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "game";
    enum class Tab { Overview, Lobbies, Board, Servers };
    struct TabDef {
        Tab tab;
        const char *key, *icon, *label;
    };

    GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
             core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, core::online::IGameCommunity &community,
             IRemotePictures &pictures, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void Frame(kit::Ui &ui) override;

  private:
    void Hero(kit::Ui &ui, const core::games::LibraryGame &g, const core::online::CommunitySnapshot &c, uint32_t accent, float top, float bottom);
    float ActionBar(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const core::online::CommunitySnapshot &c,
                    uint32_t accent, float x0, float y, float x1);
    void Progress(kit::Ui &ui, const core::games::SetupSnapshot &s, float x0, float cy, float x1, uint32_t accent);
    float Notes(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1);
    float Tabs(kit::Ui &ui, const std::vector<TabDef> &tabs, uint32_t accent, float x0, float y, float x1);
    float Overview(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const core::online::CommunitySnapshot &c,
                   uint32_t accent, float x0, float y, float x1);
    float Checklist(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1);
    float Failure(kit::Ui &ui, const core::games::SetupSnapshot &s, float x0, float y, float x1);
    void BeginSetup(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan);
    void PickCopy(const core::games::LibraryGame &g, bool file);
    void ChooseCopyMode(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy);
    void StartSetup(const std::string &copy, bool in_place);
    void Modals(kit::Ui &ui, const core::games::LibraryGame &g);
    std::string PlanText(const core::games::LibraryGame &g, const core::games::SetupPlan &plan) const;

    INavigator &navigator_;
    IAppControl &app_;
    core::games::IGameService &games_;
    IGameArt &art_;
    GameSelection &selection_;
    core::online::IGameCommunity &community_;
    IRemotePictures &pictures_;
    const core::i18n::ITextCatalog &text_;
    GameCommunityView view_;
    Tab tab_ = Tab::Overview;
    std::string scope_;                     // the leaderboard shown (a ranked game's mode; "" its first)
    std::string shown_game_;                // the game the tab and the board are for
    uint64_t seen_setup_ = 0, seen_play_ = 0;
    bool swap_agreed_ = false;
    std::string picked_copy_;               // the copy picked, while the player says how to use it
    std::string error_code_, error_detail_; // why Set up or Play did not start
};

} // namespace infinity::ui
