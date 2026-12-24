#include "core/games/PlayPreparation.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/mods/ModList.h"
#include "core/online/Endpoints.h"
#include "core/platform/Paths.h"
#include "core/settings/Ini.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

// The online mod, when the recomp starts it as any other (no arguments of its own, or its own front end, which is opened
// without them), named in the recomp's list of mods: a list made elsewhere (the game's own menu) may leave it out, and the
// game would start without it. A front end that is another program has a list of its own.
void ListOnlineMod(const InstallFacts &facts, bool front_end) {
    const InfinityProfile &game = facts.game->infinity;
    if (!game.mod || !game.mods) return;
    const bool by_list = game.mod->launch_args.empty() || (front_end && facts.FrontEndProgram().empty());
    if (!by_list) return; // started by its arguments
    const auto list = mods::MakeModList(game.mods->list, mods::ModListPath(facts));
    const auto enabled = list ? list->Enabled() : std::nullopt;
    if (!enabled || std::find(enabled->begin(), enabled->end(), game.mod->id) != enabled->end()) return; // it loads
    if (list->Set(game.mod->id, true, {})) log::Info("play: {} put in the list of mods", game.mod->name);
    else log::Warning("play: {} could not be put in the list of mods ({})", game.mod->name, game.mods->list.file);
}

std::string ReadText(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    return text.str();
}

// One spelling for an origin of accounts: without the mods' "#identity" mark, Infinity's provider under one name.
std::string SameOrigin(const std::string &address) {
    const std::string url = online::NormalizeServiceUrl(address.substr(0, address.find('#')));
    return online::IsOfficialIdentity(url) ? std::string(online::kOfficialIdentity) : url;
}

// The mod core's own copies of an account ("acct.list", "acct.<slot>.*") and, in a Wine prefix, the account store it
// keeps there: the launcher's store is not the one the game reads, so an account changed in the launcher must not
// come back from them. Only the copies of this origin with another account go; the store is made again from the rest.
void DropStaleCopies(std::vector<settings::IniChange> &changes, const std::string &before, const std::string &origin,
                     const identity::Account *account, const fs::path &windows_appdata) {
    bool stale = false;
    std::string kept;
    std::istringstream list(settings::IniValue(before, "acct.list").value_or(""));
    for (std::string slot; std::getline(list, slot, ',');) {
        const std::string at = "acct." + slot + ".";
        auto value = [&](const char *field) { return settings::IniValue(before, at + field).value_or(""); };
        if (SameOrigin(value("server")) != origin || (account && value("name") == account->name && value("pin") == account->secret)) {
            kept += (kept.empty() ? "" : ",") + slot;
            continue;
        }
        stale = true;
        for (const char *field : {"server", "name", "pin", "consent", "privacy", "discord"}) changes.push_back({"", at + field, "", false});
    }
    if (!stale) return;
    changes.push_back({"", "acct.list", kept, false});
    std::error_code ec;
    fs::remove(windows_appdata / "Infinity" / "accounts.dat", ec);
}

// The player's account for the server's accounts, in the mod's settings.
void AddAccount(std::vector<settings::IniChange> &changes, const ModSpec::Online &online, const OnlineEndpoints &to, const std::string &before,
                identity::IAccountStore &accounts, const fs::path &windows_appdata) {
    using Read = identity::IAccountStore::Read;
    identity::Account account;
    if (online.secret_key.empty()) { // the mod signs in nowhere: it only shows a name, the player's own if they set one
        if (!online.name_key.empty() && accounts.Load(SameOrigin(to.player_identity), &account) == Read::Found)
            changes.push_back({"", online.name_key, account.name, true});
        return;
    }
    if (to.server.empty() || online.name_key.empty()) return; // the mod's own choice of server, and its account
    const std::string origin = SameOrigin(to.identity.empty() ? to.server : to.identity);
    Read read = accounts.Load(origin, &account);
    if (read == Read::Found && (account.name.empty() || account.secret.empty())) read = Read::None;
    auto set = [&](const std::string &key, const std::string &value) {
        if (!key.empty()) changes.push_back({"", key, value, false});
    };
    if (read == Read::Found) {
        set(online.name_key, account.name); // never without its key: a mod may register a name that has none
        set(online.secret_key, account.secret);
        set(online.consent_key, account.consent ? "1" : "0");
        set(online.discord_key, account.discord ? "1" : "");
        if (!windows_appdata.empty()) DropStaleCopies(changes, before, origin, &account, windows_appdata);
        return;
    }
    // no account there: one made in the game itself stays, one of another origin or signed out since goes
    const std::string name = settings::IniValue(before, online.name_key).value_or("");
    if (name.empty()) return;
    const std::string was_identity = settings::IniValue(before, online.identity_key).value_or("");
    const std::string was_server = settings::IniValue(before, online.server_key).value_or("");
    std::string was = was_identity.empty() ? was_server : was_identity;
    if (was.empty()) was = online::kOfficialIdentity; // the mods' own default is Infinity's
    const bool elsewhere = SameOrigin(was) != origin;
    const bool signed_out = read == Read::None && account.signed_out == name;
    if (!elsewhere && !signed_out) return;
    for (const std::string &key : {online.name_key, online.secret_key, online.consent_key, online.discord_key}) set(key, "");
    if (signed_out && !windows_appdata.empty()) DropStaleCopies(changes, before, origin, nullptr, windows_appdata);
}

} // namespace

void ModSettingsPreparation::BeforePlay(const InstallFacts &facts, const LaunchContext &context) {
    if (!facts.game) return;
    const InfinityProfile &game = facts.game->infinity;
    const Placeholders places = facts.Places();
    // nothing goes into the folder of a mod that is not there: a file alone in it would pass for the mod
    auto nowhere = [&](const fs::path &file) {
        return game.mod && !facts.mod_installed && system::PathWithin(file, facts.ModsDir() / platform::FromUtf8(game.mod->id));
    };
    for (const SettingDefault &d : game.setting_defaults) {
        const settings::IniChange change{d.section, d.key, d.value, true};
        const fs::path file = places.Path(d.file);
        if (nowhere(file)) continue;
        if (!settings::EditIniFile(file, {change})) log::Warning("play: {} could not be written", d.file);
    }
    if (context.with_mod) ListOnlineMod(facts, context.front_end);
    // a recomp online on its own: the server picked in the launcher, where it keeps its choice
    if (!game.server_file.empty() && !nowhere(places.Path(game.server_file)))
        if (const OnlineEndpoints to = choice_.For(game); !to.server.empty()) {
            std::string text = "\"";
            for (const char c : to.server) {
                if (c == '"' || c == '\\') text += '\\';
                text += c;
            }
            text += "\"";
            const auto file = places.Path(game.server_file);
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            if (std::ofstream(file, std::ios::binary | std::ios::trunc) << text) log::Info("play: {} online on {}", game.id, to.server);
            else log::Warning("play: the server choice ({}) could not be written", game.server_file);
        }
    if (!context.with_mod || !game.mod || !game.mod->online) return;
    PrepareMod(facts, *game.mod->online, choice_.For(game));
}

void ModSettingsPreparation::PrepareMod(const InstallFacts &facts, const ModSpec::Online &online, const OnlineEndpoints &to) {
    const InfinityProfile &game = facts.game->infinity;
    const auto file = facts.Places().Path(online.settings);
    const std::string before = ReadText(file);
    std::vector<settings::IniChange> changes;
    auto set = [&](const std::string &key, const std::string &value, bool keep_when_empty) {
        if (key.empty() || (value.empty() && keep_when_empty)) return;
        changes.push_back({"", key, value, false});
    };
    set(online.server_key, to.server, true);
    set(online.identity_key, to.identity, to.server.empty()); // with a server: its own accounts ("") too
    set(online.beholder_key, to.beholder, false); // "": the mod's default
    set(online.store_key, "1", true);
    AddAccount(changes, online, to, before, accounts_, facts.windows_appdata);
    const bool written = settings::EditIniFile(file, changes);
#if !defined(_WIN32)
    if (written && !online.secret_key.empty()) { // it holds the player's key: theirs alone to read, as the account store is
        std::error_code ec;
        fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, ec);
    }
#endif
    if (written)
        log::Info("play: {} online on {} ({})", game.id, to.server.empty() ? "its own choice" : to.server, to.identity.empty() ? "its provider" : to.identity);
    else
        log::Warning("play: the mod's settings ({}) could not be written", online.settings);
}

} // namespace infinity::core::games
