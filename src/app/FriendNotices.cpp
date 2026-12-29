#include "app/FriendNotices.h"

#include <string_view>

#include "core/log/Log.h"
#include "ui/pages/InvitationText.h"

namespace infinity::app {

namespace {
constexpr std::string_view kKey = "invited.";
}

std::optional<std::string> FriendNotices::InvitationOf(const std::string &key) {
    if (!key.starts_with(kKey)) return std::nullopt;
    return key.substr(kKey.size());
}

std::optional<std::string> FriendNotices::Look(const core::identity::IFriends &friends, const core::games::IGameService &games, const core::i18n::IGameTexts &game_texts,
                                               core::system::INotifier *notifier, kit::Ui &ui, bool in_front, const core::i18n::ITextCatalog &text) {
    using Play = core::games::PlaySnapshot::Phase;
    const auto now = friends.Snapshot();
    if (now.revision != seen_) {
        const Play play = games.Playing().phase;
        const bool can = play != Play::Preparing && play != Play::Running && settings_.OfFriends() && !core::online::QuietNow(settings_) &&
                         (in_front || (notifier && notifier->PlayerFree()));
        if (can) {
            seen_ = now.revision;
            for (const core::identity::Invitation &inv : new_.Take(now.invitations)) {
                const std::string key = std::string(kKey) + ui::KeyOf(inv);
                const ui::InvitationText words = ui::TextOf(inv, games, game_texts, text);
                if (!in_front) { // the system keeps one at a time: the latest, and Friends has the others
                    core::log::Info("notice: an invitation to {}, {}", inv.game, notifier->Show({key, words.title, words.body}) ? "shown by the system" : "which the system did not take");
                    break;
                }
                kit::ToastSpec card;
                card.id = key, card.title = words.title, card.body = words.body;
                card.avatar = true, card.avatar_name = inv.from;
                card.pressable = true;
                card.stay_ms = 9000;
                ui.Toast(card);
            }
        }
    }
    return InvitationOf(ui.TakeToastPress(kKey));
}

} // namespace infinity::app
