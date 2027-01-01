#include "ui/pages/GameAccountView.h"

#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::games::GameAccountSnapshot;
using Phase = GameAccountSnapshot::Phase;

void GameAccountView::SignIn(core::games::IGameAccount &account) {
    const std::string page = account.SignIn({Fill(text_, "game.account.web.done"), Fill(text_, "game.account.web.failed"), Fill(text_, "game.account.web.nothing")});
    if (!page.empty()) app_.OpenUrl(page);
}

float GameAccountView::Draw(kit::Ui &ui, const std::string &game_id, float x0, float y, float x1) {
    core::games::IGameAccount *account = games_.AccountOf(game_id);
    if (!account) return 0;
    const std::string service = account->Service();
    const GameAccountSnapshot now = account->Snapshot();
    const bool in = now.phase == Phase::SignedIn;

    kit::RowSpec row;
    row.id = "game.account";
    row.icon = "user";
    row.label = Fill(text_, in ? "game.account" : "game.account.sign_in", {{"service", service}});
    row.subtitle = now.phase == Phase::InBrowser   ? Fill(text_, "game.account.browser")
                   : now.phase == Phase::Finishing ? Fill(text_, "game.account.finishing")
                   : !in                           ? Fill(text_, "game.offline.signed-out", {{"service", service}})
                   : now.name.empty()              ? Fill(text_, "game.account.in")
                                                   : Fill(text_, "account.signed_in_as", {{"name", now.name}});
    row.kind = kit::RowKind::Chevron;
    row.busy = now.phase == Phase::InBrowser || now.phase == Phase::Finishing;
    row.enabled = now.phase != Phase::Finishing;
    if (!now.error.empty()) row.captions.push_back({Fill(text_, "game.account.error." + now.error, {{"service", service}, {"detail", now.detail}}), ui.theme.pal.warn});
    const kit::Reply r = ui.Row(row, x0, y, x1);
    if (r.activated && now.phase == Phase::SignedOut) {
        SignIn(*account);
    } else if (r.activated && row.enabled) {
        kit::ModalSpec modal;
        modal.id = in ? "game.account.in" : "game.account.browser";
        modal.title = Fill(text_, in ? "game.account" : "game.account.sign_in", {{"service", service}});
        modal.body = row.subtitle;
        kit::ModalAction open, leave;
        open.label = Fill(text_, in ? "game.account.page" : "signin.open_browser");
        open.kind = kit::ButtonKind::Primary;
        leave.label = Fill(text_, in ? "account.sign_out" : "game.account.stop");
        if (!in || !account->AccountPage().empty()) modal.actions.push_back(open);
        modal.actions.push_back(leave);
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    if (const auto said = ui.PollModal("game.account.in"); said.state == kit::ModalResult::Action) {
        if (said.index == 0 && !account->AccountPage().empty()) app_.OpenUrl(account->AccountPage());
        else account->SignOut();
    }
    if (const auto said = ui.PollModal("game.account.browser"); said.state == kit::ModalResult::Action) {
        if (said.index != 0) account->CancelSignIn();
        else if (now.phase == Phase::InBrowser) SignIn(*account); // the same page again
    }
    return r.h;
}

} // namespace infinity::ui