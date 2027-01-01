#pragma once

#include <string>

#include "core/games/InstallInspector.h"

namespace infinity::core::games {

// How the player stands with the account of another service.
struct GameAccountSnapshot {
    enum class Phase { SignedOut, InBrowser, Finishing, SignedIn };
    Phase phase = Phase::SignedOut;
    std::string name; // SignedIn: the player's name there ("" not known)
    std::string page; // InBrowser: the sign-in page's address, to open it again
    // Why the last sign-in did not go through, or why it is over: "no-port", "too-long", "refused" (detail: the page's own words),
    // "no-answer", "ended" (the service took it back), "no-ticket" (signed in, but the account cannot play yet). "": nothing wrong.
    std::string error, detail;
};

// What the player reads in the browser once they are through there.
struct SignInPages {
    std::string done, failed, nothing; // failed: the page's own words come after it; nothing: a page that is not the sign-in's
};

// The account of another service a game plays online with, instead of the player's Infinity one: its launch adapter has it. Every
// call returns at once.
class IGameAccount {
  public:
    virtual ~IGameAccount() = default;
    virtual std::string Service() const = 0;                       // "OpenSmash"
    virtual bool InUse(const InstallFacts &facts) const = 0;       // the game's settings say it plays with it
    virtual GameAccountSnapshot Snapshot() const = 0;
    virtual std::string SignIn(SignInPages pages) = 0;             // the page to open in the player's browser; "" none (Snapshot says why)
    virtual void CancelSignIn() = 0;
    virtual void SignOut() = 0;
    virtual std::string AccountPage() const = 0;                   // the service's own page of the account
};

} // namespace infinity::core::games
