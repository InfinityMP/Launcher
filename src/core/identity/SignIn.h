#pragma once

#include <string>

#include "core/identity/SignInSnapshot.h"

namespace infinity::core::identity {

// What the UI may ask of the player's sign-in. Every call returns at once; the work happens elsewhere.
class ISignIn {
  public:
    virtual ~ISignIn() = default;
    virtual SignInSnapshot Snapshot() const = 0;
    virtual void BeginDiscord() = 0;
    virtual void ChooseGamertag(const std::string &name) = 0;
    virtual void Cancel() = 0;
    virtual void SignOut() = 0;
    // The provider no longer takes the account kept here: signed out as SignOut does, error_code saying why
    // (ACCOUNT_GONE: no such gamertag; ACCOUNT_DELETED: the account was deleted, a Discord sign-in restores it;
    // PIN_CHANGED: its PIN was changed elsewhere; BANNED).
    virtual void Lost(const std::string &why) = 0;
    // The provider spells the account's gamertag so by now: it was renamed.
    virtual void Renamed(const std::string &name) = 0;
};

} // namespace infinity::core::identity
