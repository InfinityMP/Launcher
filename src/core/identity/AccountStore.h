#pragma once

#include <optional>
#include <string>

namespace infinity::core::identity {

// The player's account at an identity origin, as every Infinity game keeps it.
struct Account {
    std::string name;            // the gamertag
    std::string secret;          // this device's key (never shown, never logged)
    bool discord = false;        // made or signed in with Discord
    bool consent = false;        // the privacy policy is accepted
    std::string privacy_version;
    std::string signed_out = ""; // no account (Read::None): the gamertag last signed out or deleted there, if known
};

// Where accounts are kept. The shared store is one file per user that the launcher and every mod read and write, so
// one sign-in holds in every game.
class IAccountStore {
  public:
    virtual ~IAccountStore() = default;
    enum class Read { Found, None, Unreadable };
    // The account kept for an origin. Unreadable: the store is damaged or another user's; change nothing.
    virtual Read Load(const std::string &origin, Account *out) = 0;
    virtual bool Save(const std::string &origin, const Account &account) = 0;
    // Signs the account out everywhere (every game sees it gone).
    virtual bool Remove(const std::string &origin, const std::string &name) = 0;
};

} // namespace infinity::core::identity
