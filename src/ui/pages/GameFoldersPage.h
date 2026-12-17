#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// Where the selected game's parts are, for a recomp spread over several folders (Recomp Launcher can leave it so):
// the program that starts it, its mods folder and its data folder. Each one is picked, or put back to the recomp's own.
class GameFoldersPage final : public IPage {
  public:
    static constexpr std::string_view kId = "gamefolders";

    GameFoldersPage(IAppControl &app, core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void Frame(kit::Ui &ui) override;

  private:
    enum Part { kProgram, kMods, kData, kParts };

    // The recomp's own place of each part (what an empty one means), and whether each one set is still there.
    void Look();
    void Pick(const std::string &game, Part part);
    // A part changed ("" back to the recomp's own); every part when part is kParts.
    void Change(Part part, const std::filesystem::path &path);

    IAppControl &app_;
    core::games::IGameService &games_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::array<std::string, kParts> defaults_;
    std::array<bool, kParts> missing_{};
    std::optional<std::pair<Part, std::filesystem::path>> change_; // made once the frame is drawn
    std::string error_;
};

} // namespace infinity::ui
