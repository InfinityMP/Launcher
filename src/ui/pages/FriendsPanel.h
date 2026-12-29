#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "core/identity/Friends.h"
#include "ui/nav/Pictures.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// The Friends sidebar, a sheet from the right over the dimmed page: invitations to games, requests to answer, friends
// (who plays what), requests sent, and adding someone by gamertag.
class FriendsPanel {
  public:
    FriendsPanel(core::identity::IFriends &friends, IRemotePictures &pictures, const core::i18n::ITextCatalog &text)
        : friends_(friends), pictures_(pictures), text_(text) {}

    static constexpr const char *kLayer = "friends";
    // Draws the open sidebar; false once the player closed it (Y, Back, or a tap beside it).
    bool Frame(kit::Ui &ui);

    // The signed-in player's own avatar, as the friends list gives it ("" until it has come).
    std::string MyAvatarUrl() const { return friends_.Snapshot().my_avatar_url; }
    core::identity::FriendsSnapshot Now() const { return friends_.Snapshot(); }

    // What a game is called here ("" unknown), by its id on the network; unset or unknown: as the provider calls it.
    std::function<std::string(const std::string &game)> name_of;
    std::string GameName(const std::string &game, const std::string &theirs) const {
        const std::string ours = name_of ? name_of(game) : std::string();
        return ours.empty() ? theirs : ours;
    }
    // The texts of the player's game with that id on the network (unset, or null: not theirs, or it has none).
    std::function<std::shared_ptr<const core::i18n::ITextCatalog>(const std::string &game)> texts_of;
    std::string Words(const core::identity::Invitation &inv) const; // "Invites you to ..."
    std::string Called(const core::identity::Invitation &inv) const; // what it is for, in the game's words ("" it does not say)

    // Opens a person's profile (unset: a person's card offers none).
    std::function<void(const std::string &gamertag)> open_profile;
    // Whether the player can go where a friend plays, and going there (unset: a friend's card offers it for none).
    std::function<bool(const core::identity::FriendEntry &)> can_join;
    std::function<void(const core::identity::FriendEntry &)> join;
    // Whether the player has the game an invitation is to, and going there (unset: offered for none).
    std::function<bool(const core::identity::Invitation &)> can_answer;
    std::function<void(const core::identity::Invitation &)> answer;

  private:
    enum class Act { Join, Answer, Profile, Accept, Remove }; // Answer: an invitation; Remove: decline, cancel or end
    void Do(Act act);
    std::string Doing(const core::identity::FriendEntry &f) const; // where in their game a friend is, in its words ("" not said)
    std::pair<std::string, uint32_t> Status(kit::Ui &ui, const core::identity::FriendsSnapshot &s) const;
    float Person(kit::Ui &ui, const core::identity::FriendEntry &f, const std::string &kind, float x0, float y, float x1);
    float Invited(kit::Ui &ui, const core::identity::FriendsSnapshot &s, const core::identity::Invitation &inv, float x0, float y, float x1);
    void Modals(kit::Ui &ui);

    core::identity::IFriends &friends_;
    IRemotePictures &pictures_;
    const core::i18n::ITextCatalog &text_;
    std::string add_name_;
    std::string chosen_;      // the person the open modal is about
    core::identity::Invitation invitation_; // or the invitation
    std::vector<Act> acts_;   // what its buttons do, in order
};

} // namespace infinity::ui
