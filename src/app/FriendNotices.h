#pragma once

#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "core/identity/Friends.h"
#include "core/identity/NewInvitations.h"
#include "core/online/LobbyAlerts.h"
#include "core/system/Notifier.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::app {

// Tells the player that a friend invites them: on any page of the launcher while they look at it, else through the system.
// Neither while they play, are not to be disturbed or have their quiet hours: it is told after, if it still waits. A setup, which
// may take an hour, holds nothing back.
class FriendNotices {
  public:
    explicit FriendNotices(core::settings::ISettings &settings) : settings_(settings) {}

    // Each turn of the launcher. notifier: the system's (null: none here). Answers the invitation (ui::KeyOf) whose card was pressed.
    std::optional<std::string> Look(const core::identity::IFriends &friends, const core::games::IGameService &games, const core::i18n::IGameTexts &game_texts,
                                    core::system::INotifier *notifier, kit::Ui &ui, bool in_front, const core::i18n::ITextCatalog &text);
    // One of the system's was pressed: its invitation, if it is one of these.
    static std::optional<std::string> InvitationOf(const std::string &key);

  private:
    core::online::AlertSettings settings_;
    core::identity::NewInvitations new_;
    uint64_t seen_ = 0; // the friends' revision nothing is new in
};

} // namespace infinity::app
