#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/LobbyAlerts.h"
#include "core/system/Notifier.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::app {

// Tells the player of the lobbies that open in their games: inside the launcher while they look at it, else through the system,
// and neither while they play, set a game up, are not to be disturbed or have their quiet hours (LobbyAlerts keeps those for
// later, while they are still true). Their games: those on Home, and those they follow on the site.
class LobbyNotices {
  public:
    LobbyNotices(core::settings::ISettings &settings, core::online::LobbyAlerts::Source source) : settings_(settings), alerts_(std::move(source)) {}

    // Each turn of the launcher. notifier: the system's (null: none here). Answers the game to open when one was pressed.
    std::optional<std::string> Look(const core::games::IGameService &games, core::system::INotifier *notifier, kit::Ui &ui, bool in_front,
                                    const core::i18n::ITextCatalog &text);
    // One of the system's was pressed: its game, if it is one of these.
    static std::optional<std::string> GameOf(const std::string &key);

  private:
    core::online::AlertSettings settings_;
    core::online::LobbyAlerts alerts_;
};

} // namespace infinity::app
