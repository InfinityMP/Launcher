#pragma once

#include <cstdint>
#include <string>

#include "core/identity/IdentityApi.h"

namespace infinity::core::identity {

// The consent to the Identity Provider's privacy policy, which the games' online mods need before they take a seat
// (without it they treat the account as missing). Asked once per version of the policy.
struct ConsentSnapshot {
    enum class Phase { NotNeeded, Loading, Needed, Accepting, Failed };
    Phase phase = Phase::NotNeeded;
    PrivacyPolicy policy; // Needed onwards
    std::string error;    // Failed: the server's code
    uint64_t revision = 0;
};

class IPrivacyConsent {
  public:
    virtual ~IPrivacyConsent() = default;
    virtual ConsentSnapshot Consent() const = 0;
    // Accepts the policy shown (its version), and keeps the consent with the account so every game sees it.
    virtual void AcceptPrivacy() = 0;
};

// Short-lived tokens that say who the signed-in player is, for another service (the portal, a seat server).
// Players' profiles as the Identity Provider shows them to the signed-in player (the social part of the network).
// Blocking (a worker's call). status 0 with code NOT_SIGNED_IN while there is no session.
class IPlayers {
  public:
    virtual ~IPlayers() = default;
    virtual ApiResult<PlayerCard> Player(const std::string &name) = 0; // "" the signed-in player's own
    virtual ApiStatus SetFriendsVisibility(const std::string &visibility) = 0;
};

class IIdentityTokens {
  public:
    virtual ~IIdentityTokens() = default;
    // Blocking (a worker's call). status 0 with code NOT_SIGNED_IN while there is no session.
    virtual ApiResult<std::string> IdentityToken(const std::string &aud) = 0;
};

} // namespace infinity::core::identity
