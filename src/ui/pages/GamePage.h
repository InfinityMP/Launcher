#pragma once

#include <cstdint>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/ServerChoice.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// One game: its banner, what its folder has (the checklist: files, the build, the online mod, the runner), and the
// one thing to do next (Play, Set up, Update) with the setup's progress in its place while it runs.
class GamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "game";

    GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
             core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { games_.Refresh(); }
    void Frame(kit::Ui &ui) override;

  private:
    void Banner(kit::Ui &ui, const core::games::LibraryGame &g, float bottom);
    float Checklist(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1);
    float Actions(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1);
    // the server the game plays on: automatic (the official one) or one the player picks; its height (0: no online)
    float Server(kit::Ui &ui, const core::games::LibraryGame &g, bool enabled, float x0, float y, float x1);
    float Progress(kit::Ui &ui, const core::games::SetupSnapshot &s, float x0, float y, float x1);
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
    core::online::IServerDirectory &servers_;
    core::online::IServerChoice &server_choice_;
    const core::i18n::ITextCatalog &text_;
    uint64_t seen_setup_ = 0, seen_play_ = 0;
    bool swap_agreed_ = false;
    std::string picked_copy_;               // the copy picked, while the player says how to use it
    std::string error_code_, error_detail_; // why Set up or Play did not start
};

} // namespace infinity::ui
