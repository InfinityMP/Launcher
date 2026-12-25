#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/games/LiveLibrary.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

// Whose one of a game's recomps or mods is, and the recomp it is or runs on.
inline std::string ModWhose(const core::i18n::ITextCatalog &text, const core::games::ModOption &m) {
    return (m.authors.empty() ? "" : Fill(text, "game.mod.by", {{"authors", m.authors}}) + " · ") + m.repo;
}

// Which of a game's recomps and mods: the game page's question, and Add a game's. Its choices are in the order of the options.
inline kit::ModalSpec ModPicker(const core::i18n::ITextCatalog &text, std::string id, const std::string &game, std::string body,
                                const std::vector<core::games::ModOption> &mods) {
    kit::ModalSpec modal;
    modal.id = std::move(id);
    modal.title = Fill(text, "game.mod.choose.title", {{"game", game}});
    modal.body = std::move(body);
    for (const core::games::ModOption &m : mods)
        modal.choices.push_back({m.name, ModWhose(text, m), m.in_use});
    modal.bottom = Fill(text, "common.cancel");
    return modal;
}

} // namespace infinity::ui
