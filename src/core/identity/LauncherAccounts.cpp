#include "core/identity/LauncherAccounts.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace infinity::core::identity {

namespace {

constexpr const char *kPurpose = "infinity-launcher account";

std::unique_ptr<shares::ISecretStore> OwnKeys(const std::filesystem::path &folder) {
    if (folder.empty()) return std::make_unique<shares::SessionSecrets>();
    return std::make_unique<shares::SystemSecrets>(folder / "launcher", kPurpose);
}

} // namespace

LauncherAccounts::LauncherAccounts(const std::string &dir) : shared(dir), own(OwnKeys(shared.Folder())), store(shared, *own) {}

bool IsDeviceKey(const std::string &s) {
    const auto hex = [&](size_t from, size_t n) {
        return std::all_of(s.begin() + static_cast<std::ptrdiff_t>(from), s.begin() + static_cast<std::ptrdiff_t>(from + n),
                           [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    };
    return s.size() == 43 && s.starts_with("d.") && s[10] == '.' && hex(2, 8) && hex(11, 32);
}

std::string DeviceKeyId(const std::string &key) { return IsDeviceKey(key) ? key.substr(2, 8) : ""; }

bool SecretIsOurs(const Account &a) {
    const bool pin = a.secret.size() == 6 && std::all_of(a.secret.begin(), a.secret.end(), [](char c) { return c >= '0' && c <= '9'; });
    return IsDeviceKey(a.secret) || (a.discord && pin);
}

std::optional<LauncherAccountStore::Kept> LauncherAccountStore::Find(const std::string &origin) {
    const auto text = own_.Get(origin);
    if (!text) return std::nullopt;
    std::istringstream lines(*text);
    Kept k;
    for (std::string *field : std::array{&k.name, &k.own, &k.games, &k.games_before}) std::getline(lines, *field);
    if (k.name.empty() || k.own.empty() || !IsDeviceKey(k.games)) return std::nullopt;
    return k;
}

bool LauncherAccountStore::Put(const std::string &origin, const Kept &k) {
    if (!own_.Put(origin, k.name + "\n" + k.own + "\n" + k.games + "\n" + k.games_before)) return false;
    const auto read = Find(origin); // the own key is about to leave the shared store: it must be here
    return read && read->name == k.name && read->own == k.own && read->games == k.games;
}

IAccountStore::Read LauncherAccountStore::Load(const std::string &origin, Account *out) {
    const std::lock_guard lock(mutex_);
    const Read read = shared_.Load(origin, out);
    if (read == Read::Found) {
        if (const auto kept = Find(origin); kept && kept->Holds(*out)) out->secret = kept->own;
    } else if (read == Read::None && !out->signed_out.empty()) {
        own_.Erase(origin); // signed out in a game
    }
    return read;
}

bool LauncherAccountStore::Save(const std::string &origin, const Account &account) {
    const std::lock_guard lock(mutex_);
    Account shared = account;
    if (auto kept = Find(origin)) {
        Account now;
        const bool same = kept->own == account.secret && shared_.Load(origin, &now) == Read::Found && kept->Holds(now) &&
                          (kept->name == account.name || IsDeviceKey(kept->own)); // renamed; a PIN alike may be another's
        if (same) {
            shared.secret = now.secret;
            if (kept->name != account.name) {
                kept->name = account.name;
                if (!Put(origin, *kept)) return false;
            }
        } else {
            own_.Erase(origin); // another account, or a sign-in anew
        }
    }
    return shared_.Save(origin, shared);
}

bool LauncherAccountStore::Remove(const std::string &origin, const std::string &name) {
    const std::lock_guard lock(mutex_);
    if (!shared_.Remove(origin, name)) return false;
    own_.Erase(origin);
    return true;
}

std::string LauncherAccountStore::GamesKey(const std::string &origin) {
    const std::lock_guard lock(mutex_);
    Account a;
    if (shared_.Load(origin, &a) != Read::Found) return "";
    const auto kept = Find(origin);
    return kept && kept->Holds(a) ? a.secret : "";
}

bool LauncherAccountStore::GiveGames(const std::string &origin, const std::string &own, const std::string &key) {
    const std::lock_guard lock(mutex_);
    Account a;
    if (!IsDeviceKey(key) || own == key || shared_.Load(origin, &a) != Read::Found || !SecretIsOurs(a)) return false;
    const auto before = Find(origin);
    const bool replaces = before && before->Holds(a);
    if (own != (replaces ? before->own : a.secret)) return false;
    if (!Put(origin, {a.name, own, key, replaces ? a.secret : ""})) return false;
    a.secret = key;
    return shared_.Save(origin, a); // or the games keep what they have, which is still known here
}

bool LauncherAccountStore::GiveOwn(const std::string &origin) {
    const std::lock_guard lock(mutex_);
    Account a;
    if (shared_.Load(origin, &a) != Read::Found) return false;
    const auto kept = Find(origin);
    if (!kept || !kept->Holds(a)) return false;
    a.secret = kept->own;
    if (!shared_.Save(origin, a)) return false;
    own_.Erase(origin);
    return true;
}

} // namespace infinity::core::identity
