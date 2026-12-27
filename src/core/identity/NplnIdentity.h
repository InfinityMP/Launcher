#pragma once

#include <filesystem>
#include <string>

#include "core/identity/AccountStore.h"
#include "core/identity/IdentityApi.h"

namespace infinity::core::identity {

// The Infinity network's Identity Provider.
inline constexpr const char *kInfinityIdentity = "https://id.infinitymp.dev";

// IIdentityApi over the npln core's seatapi (the same calls the Infinity mods make).
class NplnIdentityApi final : public IIdentityApi {
  public:
    // origin: the provider's base URL ("https://id.infinitymp.dev").
    explicit NplnIdentityApi(const std::string &origin);

    const std::string &Origin() const override { return origin_; }
    ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &device) override;
    ApiResult<SignInProgress> PollDiscordSignIn(const std::string &poll_token) override;
    ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &poll_token, const std::string &gamertag) override;
    ApiResult<Presence> StartPresence(const std::string &name, const std::string &secret, bool quiet) override;
    ApiStatus EndPresence(const std::string &token) override;
    ApiResult<PrivacyPolicy> Privacy() override;
    ApiStatus AcceptPrivacy(const std::string &presence_token, const std::string &version) override;
    ApiResult<std::string> IdentityToken(const std::string &presence_token, const std::string &aud) override;
    ApiResult<std::vector<std::string>> PlayKeys(const std::string &presence_token) override;
    ApiResult<std::string> MakePlayKey(const std::string &presence_token) override;
    ApiResult<FriendList> Friends(const std::string &token, const std::string &since) override;
    ApiResult<std::vector<Invitation>> Invitations(const std::string &token) override;
    ApiStatus ActOnFriend(const std::string &token, FriendAction action, const std::string &name) override;
    ApiResult<PlayerCard> Player(const std::string &token, const std::string &name) override;
    ApiStatus SetFriendsVisibility(const std::string &token, const std::string &visibility) override;

  private:
    std::string origin_;   // as seatapi_base spells it: the key accounts are kept under
    std::string accounts_; // the accounts address (origin + "#identity"): routes go to /identity/v1
};

// IAccountStore over the npln core's shared store (%APPDATA%\Infinity\accounts.dat, ~/.config/infinity/accounts.dat).
class SharedAccountStore final : public IAccountStore {
  public:
    // dir: where the store is kept instead of the user's own folder (tests, screenshots); empty: the shared one.
    explicit SharedAccountStore(const std::string &dir = {});
    std::filesystem::path Folder() const; // empty: the user has none
    Read Load(const std::string &origin, Account *out) override;
    bool Save(const std::string &origin, const Account &account) override;
    bool Remove(const std::string &origin, const std::string &name) override;
};

} // namespace infinity::core::identity
