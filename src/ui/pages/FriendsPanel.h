#pragma once

#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/identity/Friends.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// The Friends sidebar: requests to answer, friends (who plays what), requests sent, and adding someone by gamertag.
class FriendsPanel {
  public:
    FriendsPanel(core::identity::IFriends &friends, const core::i18n::ITextCatalog &text) : friends_(friends), text_(text) {}

    void Frame(kit::Ui &ui, const kit::Rect &area);

  private:
    float Header(kit::Ui &ui, const core::identity::FriendsSnapshot &s, float x0, float y, float x1);
    float Person(kit::Ui &ui, const core::identity::FriendEntry &f, const std::string &kind, float x0, float y, float x1);
    void Modals(kit::Ui &ui);

    core::identity::IFriends &friends_;
    const core::i18n::ITextCatalog &text_;
    std::string add_name_;
    std::string chosen_;      // the person the open modal is about
};

} // namespace infinity::ui
