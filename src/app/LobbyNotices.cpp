#include "app/LobbyNotices.h"

#include <algorithm>
#include <ctime>
#include <string_view>

#include "ui/pages/PageText.h"

namespace infinity::app {

namespace {

constexpr std::string_view kKey = "lobby.";

int HourNow() {
    const std::time_t now = std::time(nullptr);
    std::tm here{};
#ifdef _WIN32
    localtime_s(&here, &now);
#else
    localtime_r(&now, &here);
#endif
    return here.tm_hour;
}

} // namespace

std::optional<std::string> LobbyNotices::GameOf(const std::string &key) {
    if (!key.starts_with(kKey)) return std::nullopt;
    return key.substr(kKey.size());
}

std::optional<std::string> LobbyNotices::Look(const core::games::IGameService &games, core::system::INotifier *notifier, kit::Ui &ui, bool in_front,
                                              const core::i18n::ITextCatalog &text) {
    using Play = core::games::PlaySnapshot::Phase;
    const Play play = games.Playing().phase;
    const bool busy = play == Play::Preparing || play == Play::Running || games.Setup().phase == core::games::SetupSnapshot::Phase::Running;
    const bool can = settings_.On() && !busy && (in_front || (notifier && notifier->PlayerFree())) && !core::online::InQuietHours(settings_.Quiet(), HourNow());
    alerts_.CanTell(can);
    if (can) {
        const std::vector<std::string> follows = alerts_.Follows();
        for (const core::online::LobbyAlert &alert : alerts_.Take()) {
            const core::games::GameDescriptor *game = nullptr;
            for (const core::games::LibraryGame &g : games.Games())
                if (g.facts.game && g.facts.game->infinity.server_game == alert.game) game = g.facts.game;
            if (!game && std::find(follows.begin(), follows.end(), alert.game) != follows.end())
                for (const core::games::GameDescriptor &g : games.Catalog().All())
                    if (g.infinity.server_game == alert.game) game = &g;
            if (!game || !settings_.Wants(game->Id())) continue;
            const std::string key = std::string(kKey) + game->Id(), title = ui::Fill(text, "alert.lobby.title", {{"game", game->Name()}});
            const std::string body = alert.players > 0 ? ui::Fill(text, "alert.lobby.players", {{"count", std::to_string(alert.players)}}) : ui::Fill(text, "alert.lobby.body");
            if (in_front) {
                kit::ToastSpec card;
                card.id = key, card.title = title, card.body = body;
                card.icon = "friends";
                card.pressable = true;
                card.stay_ms = 9000;
                ui.Toast(card);
            } else {
                notifier->Show({key, title, body});
            }
        }
    }
    return GameOf(ui.TakeToastPress(kKey));
}

} // namespace infinity::app
