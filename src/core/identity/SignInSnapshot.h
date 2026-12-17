#pragma once

#include <cstdint>
#include <string>

namespace infinity::core::identity {

// Where the player's sign-in is: a copy the UI draws from.
struct SignInSnapshot {
    enum class Phase {
        SignedOut,  // no account here: "Sign in with Discord"
        Starting,   // asking the provider for a code
        Waiting,    // code and page shown; the browser has not come back from Discord
        Confirming, // the browser shows the confirmation page
        Choosing,   // a new Discord account: pick a gamertag
        Finishing,  // the gamertag is being kept
        SignedIn,   // an account is kept on this computer
    };
    Phase phase = Phase::SignedOut;
    std::string code, url;          // Waiting, Confirming
    std::string suggested, discord_name;
    std::string name;               // SignedIn: the gamertag
    std::string avatar_url;
    std::string error_code, error;  // what the last step that failed said ("" none)
    bool offline = false;           // the last call got no answer
    uint64_t revision = 0;          // grows with every change
};

} // namespace infinity::core::identity
