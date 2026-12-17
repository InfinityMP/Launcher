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
};

} // namespace infinity::core::identity
