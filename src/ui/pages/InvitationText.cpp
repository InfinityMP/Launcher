#include "ui/pages/InvitationText.h"

#include "core/identity/Saying.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

std::string NameOnNetwork(const core::games::IGameService &games, const std::string &game) {
    for (const auto &g : games.Catalog().All())
        if (g.infinity.server_game == game) return g.Name();
    return {};
}

std::shared_ptr<const core::i18n::ITextCatalog> TextsOnNetwork(const core::games::IGameService &games, const core::i18n::IGameTexts &texts, const std::string &game) {
    for (const core::games::LibraryGame &g : games.Games())
        if (g.facts.game && g.facts.game->infinity.server_game == game) return texts.OverEnglish(g.entry.game_id);
    return nullptr;
}

InvitationText TextOf(const core::identity::Invitation &inv, const core::games::IGameService &games, const core::i18n::IGameTexts &game_texts,
                      const core::i18n::ITextCatalog &text) {
    std::string name = NameOnNetwork(games, inv.game);
    if (name.empty()) name = inv.game_name.empty() ? inv.game : inv.game_name;
    const std::string called = inv.say.key.empty() ? "" : core::identity::WordsOf(TextsOnNetwork(games, game_texts, inv.game).get(), "notice", inv.say, inv.from);
    if (!called.empty()) return {name, called};
    return {inv.from, Fill(text, "friends.invites", {{"game", name}})};
}

} // namespace infinity::ui
