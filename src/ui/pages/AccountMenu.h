#pragma once

#include "core/i18n/TextCatalog.h"
#include "core/identity/SignIn.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// The account's modal: who is signed in, what the account is for, View profile (where the page offers it) and Sign
// out, which it does itself. Home's account button and the player's own profile open it.
class AccountMenu {
  public:
    AccountMenu(core::identity::ISignIn &signin, const core::i18n::ITextCatalog &text) : signin_(signin), text_(text) {}

    void Open(kit::Ui &ui, bool offer_profile);
    // Every frame: true once the player picked View profile.
    bool ProfileChosen(kit::Ui &ui);

  private:
    static constexpr const char *kModal = "account.modal";
    core::identity::ISignIn &signin_;
    const core::i18n::ITextCatalog &text_;
    bool offer_profile_ = false;
};

} // namespace infinity::ui
