#pragma once

#include <memory>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "core/identity/IdentityApi.h"

namespace infinity::ui {

// What a game is called here, by its id on the network ("" unknown).
std::string NameOnNetwork(const core::games::IGameService &games, const std::string &game);
// The texts of the player's game with that id on the network (null: not theirs, or it has none).
std::shared_ptr<const core::i18n::ITextCatalog> TextsOnNetwork(const core::games::IGameService &games, const core::i18n::IGameTexts &texts, const std::string &game);

// An invitation as a card or a notification says it: the friend and "Invites you to ...", or the game and what it is for in its
// own words, which name the friend.
struct InvitationText {
    std::string title, body;
};
InvitationText TextOf(const core::identity::Invitation &inv, const core::games::IGameService &games, const core::i18n::IGameTexts &game_texts,
                      const core::i18n::ITextCatalog &text);

// Which one it is, for a card's or a notification's key and for Home to answer.
inline std::string KeyOf(const core::identity::Invitation &inv) { return inv.from + "." + inv.game; }

} // namespace infinity::ui
