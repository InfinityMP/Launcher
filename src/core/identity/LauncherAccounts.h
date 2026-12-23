#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "core/identity/AccountStore.h"
#include "core/identity/NplnIdentity.h"
#include "core/shares/SecretStore.h"

namespace infinity::core::identity {

// The key the games sign in with. Every game reads the shared store, so the player's own key, which can do anything to
// the account, does not belong there: the provider makes one that only plays, and the own one stays with the launcher.
class IGamesKey {
  public:
    virtual ~IGamesKey() = default;
    // "" while the games use the player's own.
    virtual std::string GamesKey(const std::string &origin) = 0;
    // The games use key from now on, made for the account that own signs in. false: nothing changed (another account is
    // signed in by now).
    virtual bool GiveGames(const std::string &origin, const std::string &own, const std::string &key) = 0;
    // The games use the player's own again (a provider that makes no such keys). false: nothing changed.
    virtual bool GiveOwn(const std::string &origin) = 0;
};

// The accounts as the launcher knows them: those of the shared store, each with the player's own key where the games
// have one that only plays. Who is signed in is the shared store's word, so a game that signs in or out does it here too.
class LauncherAccountStore final : public IAccountStore, public IGamesKey {
  public:
    LauncherAccountStore(IAccountStore &shared, shares::ISecretStore &own) : shared_(shared), own_(own) {}
    Read Load(const std::string &origin, Account *out) override;
    bool Save(const std::string &origin, const Account &account) override;
    bool Remove(const std::string &origin, const std::string &name) override;
    std::string GamesKey(const std::string &origin) override;
    bool GiveGames(const std::string &origin, const std::string &own, const std::string &key) override;
    bool GiveOwn(const std::string &origin) override;

  private:
    // The player's own key at an origin, and what the games have there instead (two while one replaces the other).
    struct Kept {
        std::string name, own, games, games_before;
        bool Holds(const Account &a) const { return a.name == name && (a.secret == games || (!games_before.empty() && a.secret == games_before)); }
    };
    std::optional<Kept> Find(const std::string &origin);
    bool Put(const std::string &origin, const Kept &kept);

    std::mutex mutex_;
    IAccountStore &shared_;
    shares::ISecretStore &own_;
};

// The account stores of one run of the launcher. dir: another folder than the user's own (tests, screenshots).
struct LauncherAccounts {
    explicit LauncherAccounts(const std::string &dir);
    SharedAccountStore shared;                  // what the games read
    std::unique_ptr<shares::ISecretStore> own;  // the player's own keys: <the shared store's folder>/launcher
    LauncherAccountStore store;
};

// "d.<8 hex digits>.<32 hex digits>": a key a sign-in with Discord gave this device, or one that only plays. Not a PIN.
bool IsDeviceKey(const std::string &secret);
// What the provider lists a key by.
std::string DeviceKeyId(const std::string &key);
// The account signs in with a key, or with the PIN of a gamertag made through Discord, which its player was never shown.
// A PIN the player knows is theirs to use in any game.
bool SecretIsOurs(const Account &account);

} // namespace infinity::core::identity
