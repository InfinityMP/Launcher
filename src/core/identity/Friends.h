#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/identity/AccountStore.h"
#include "core/identity/IdentityApi.h"
#include "core/identity/LauncherAccounts.h"
#include "core/identity/Session.h"
#include "core/identity/SignIn.h"

namespace infinity::core::identity {

struct FriendsSnapshot {
    enum class Phase { Off, Connecting, Online, Offline }; // Off: signed out
    Phase phase = Phase::Off;
    std::vector<FriendEntry> friends, incoming, outgoing; // friends: playing first, then online, then offline; by name
    std::vector<Invitation> invitations; // to games, the latest first
    std::string my_avatar_url; // the signed-in player's own avatar, as the friends list gives it
    std::string error_code;  // the last action's refusal (NAME_NOT_FOUND, ALREADY_FRIENDS, ...); "" none
    uint64_t acted = 0;      // how many actions have ended (error_code says how the last one did): they end in order
    uint64_t revision = 0;
};

// The player's friends, kept up to date while signed in. Every call returns at once.
class IFriends {
  public:
    virtual ~IFriends() = default;
    virtual FriendsSnapshot Snapshot() const = 0;
    virtual void Request(const std::string &name) = 0; // asks name, or accepts name's request
    virtual void Accept(const std::string &name) = 0;
    virtual void Remove(const std::string &name) = 0;  // rejects, cancels or ends
};

// Signs the account in for presence (it shows online to friends) and long-polls the list; actions run on a second
// thread so they never wait for a poll. A refused token signs in again; no answer retries with a growing pause. The
// session it holds also answers for the privacy consent and for identity tokens, and gets the games a key of their own.
class FriendsService final : public IFriends, public IPrivacyConsent, public IIdentityTokens, public IPlayers {
  public:
    // games: where the games find their key; null leaves them the player's own.
    FriendsService(std::shared_ptr<IIdentityApi> api, IAccountStore &store, ISignIn &signin, IGamesKey *games = nullptr);
    ~FriendsService() override; // returns at once: a poll in flight ends on its own

    void Start();
    // The launcher has no window (it is in the system tray): friends do not see the player online for that. The list, the
    // invitations and the tokens go on. Returns at once.
    void Quiet(bool on);
    FriendsSnapshot Snapshot() const override;
    void Request(const std::string &name) override;
    void Accept(const std::string &name) override;
    void Remove(const std::string &name) override;
    ConsentSnapshot Consent() const override;
    void AcceptPrivacy() override;
    ApiResult<std::string> IdentityToken(const std::string &aud) override;
    ApiResult<PlayerCard> Player(const std::string &name) override;
    ApiStatus SetFriendsVisibility(const std::string &visibility) override;

    // The order the sidebar lists friends in. Pure.
    static void Sort(std::vector<FriendEntry> &friends);

    struct Shared; // public for the action thread's jobs (Friends.cpp)

  private:
    std::shared_ptr<Shared> shared_;
};

} // namespace infinity::core::identity
