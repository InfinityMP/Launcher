#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/games/GameService.h"
#include "core/games/LiveLibrary.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

// Whose one of a game's recomps or mods is, and that it is a community mod.
inline std::string ModBy(const core::i18n::ITextCatalog &text, const core::games::ModOption &m) {
    std::string by = m.By().empty() ? "" : Fill(text, "game.mod.by", {{"authors", m.By()}});
    if (!m.trusted) by += (by.empty() ? "" : " · ") + Fill(text, "game.mod.community");
    return by;
}

// The same, and first of a recomp without a mod that it has the multiplayer itself.
inline std::string ModKind(const core::i18n::ITextCatalog &text, const core::games::ModOption &m) {
    const std::string by = ModBy(text, m);
    if (!m.recomp_name.empty()) return by;
    return Fill(text, "game.recomp.multiplayer") + (by.empty() ? "" : " · " + by);
}

// The same, and the repository of the recomp it is or runs on.
inline std::string ModWhose(const core::i18n::ITextCatalog &text, const core::games::ModOption &m) {
    const std::string by = ModKind(text, m);
    return (by.empty() ? "" : by + " · ") + m.repo;
}

// Before anything of a community mod is installed. The focus starts on Cancel; its one action is yes.
inline kit::ModalSpec CommunityModal(const core::i18n::ITextCatalog &text, std::string id, const core::games::CommunityApp &community) {
    kit::ModalSpec modal;
    modal.id = std::move(id);
    modal.title = Fill(text, "game.mod.community.title");
    modal.paras.push_back({Fill(text, "game.mod.community.body", {{"app", community.name}, {"developer", community.developer}}), kit::ModalPara::Plain});
    kit::ModalAction yes;
    yes.label = Fill(text, "game.mod.community.install");
    modal.actions = {yes};
    modal.bottom = Fill(text, "common.cancel");
    return modal;
}

// Which of a game's recomps and mods: the game page's question, and Add a game's. Its choices are in the order of the options.
inline kit::ModalSpec ModPicker(const core::i18n::ITextCatalog &text, std::string id, const std::string &game, std::string body,
                                const std::vector<core::games::ModOption> &mods) {
    kit::ModalSpec modal;
    modal.id = std::move(id);
    modal.title = Fill(text, "game.mod.choose.title", {{"game", game}});
    modal.body = std::move(body);
    for (const core::games::ModOption &m : mods)
        modal.choices.push_back({m.Title(), ModWhose(text, m), m.in_use});
    modal.bottom = Fill(text, "common.cancel");
    return modal;
}

} // namespace infinity::ui
