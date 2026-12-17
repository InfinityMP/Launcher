#include "ui/pages/AccountMenu.h"

#include "ui/pages/PageText.h"

namespace infinity::ui {

void AccountMenu::Open(kit::Ui &ui, bool offer_profile) {
    offer_profile_ = offer_profile;
    kit::ModalSpec modal;
    modal.id = kModal;
    modal.title = Fill(text_, "account.signed_in_as", {{"name", signin_.Snapshot().name}});
    modal.body = Fill(text_, "account.body");
    if (offer_profile) {
        kit::ModalAction profile;
        profile.label = Fill(text_, "profile.view");
        profile.kind = kit::ButtonKind::Primary;
        modal.actions.push_back(profile);
    }
    kit::ModalAction sign_out;
    sign_out.label = Fill(text_, "account.sign_out");
    sign_out.kind = kit::ButtonKind::Danger;
    modal.actions.push_back(sign_out);
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

bool AccountMenu::ProfileChosen(kit::Ui &ui) {
    const kit::ModalResult result = ui.PollModal(kModal);
    if (result.state != kit::ModalResult::Action) return false;
    if (offer_profile_ && result.index == 0) return true;
    signin_.SignOut();
    return false;
}

} // namespace infinity::ui
