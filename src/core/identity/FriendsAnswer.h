#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "core/identity/IdentityApi.h"

namespace infinity::core::identity {

// GET /identity/v1/friends read into the lists, and nothing in it trusted: who has no sound name is left out, texts are
// cleaned and cut, a picture is Discord's or none, and a friend's place is one a game may be given. nullopt when it is no
// such answer. Pure.
std::optional<FriendList> ParseFriends(std::string_view json);

// GET /identity/v1/invites/waiting, read as carefully: one without a sound name or game is left out. Pure.
std::vector<Invitation> ParseInvitations(std::string_view json);

} // namespace infinity::core::identity