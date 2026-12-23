#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "core/identity/Friends.h"
#include "ui/nav/Pictures.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// The Friends sidebar, a sheet from the right over the dimmed page: requests to answer, friends (who plays what),
// requests sent, and adding someone by gamertag.
class FriendsPanel {
  public:
    FriendsPanel(core::identity::IFriends &friends, IRemotePictures &pictures, const core::i18n::ITextCatalog &text)
        : friends_(friends), pictures_(pictures), text_(text) {}

    static constexpr const char *kLayer = "friends";
    // Draws the open sidebar; false once the player closed it (Y, Back, or a tap beside it).
    bool Frame(kit::Ui &ui);

    // The signed-in player's own avatar, as the friends list gives it ("" until it has come).
    std::string MyAvatarUrl() const { return friends_.Snapshot().my_avatar_url; }

    // Opens a person's profile (unset: a person's card offers none).
    std::function<void(const std::string &gamertag)> open_profile;
    // Whether the player can go where a friend plays, and going there (unset: a friend's card offers it for none).
    std::function<bool(const core::identity::FriendEntry &)> can_join;
    std::function<void(const core::identity::FriendEntry &)> join;

  private:
    enum class Act { Join, Profile, Accept, Remove }; // Remove: decline, cancel or end
    void Do(Act act);
    std::pair<std::string, uint32_t> Status(kit::Ui &ui, const core::identity::FriendsSnapshot &s) const;
    float Person(kit::Ui &ui, const core::identity::FriendEntry &f, const std::string &kind, float x0, float y, float x1);
    void Modals(kit::Ui &ui);

    core::identity::IFriends &friends_;
    IRemotePictures &pictures_;
    const core::i18n::ITextCatalog &text_;
    std::string add_name_;
    std::string chosen_;      // the person the open modal is about
    std::vector<Act> acts_;   // what its buttons do, in order
};

} // namespace infinity::ui
