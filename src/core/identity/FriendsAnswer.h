#pragma once

#include <optional>
#include <string_view>

#include "core/identity/IdentityApi.h"

namespace infinity::core::identity {

// GET /identity/v1/friends read into the lists, and nothing in it trusted: who has no sound name is left out, texts are
// cleaned and cut, a picture is Discord's or none, and a friend's place is one a game may be given. nullopt when it is no
// such answer. Pure.
std::optional<FriendList> ParseFriends(std::string_view json);

} // namespace infinity::core::identity