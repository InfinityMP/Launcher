#include "core/games/PlayPreparation.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/mods/ModList.h"
#include "core/settings/Ini.h"

namespace infinity::core::games {

namespace {

// The online mod, when the recomp starts it as any other (no arguments of its own), named in the recomp's list of
// mods: a list made elsewhere (the game's own menu) may leave it out, and the game would start without it.
void ListOnlineMod(const InstallFacts &facts) {
    const InfinityProfile &game = facts.game->infinity;
    if (!game.mod || !game.mod->launch_args.empty() || !game.mods) return; // no mod, or started by its arguments
    const auto list = mods::MakeModList(game.mods->list, mods::ModListPath(facts));
    const auto enabled = list ? list->Enabled() : std::nullopt;
    if (!enabled || std::find(enabled->begin(), enabled->end(), game.mod->id) != enabled->end()) return; // it loads
    if (list->Set(game.mod->id, true, {})) log::Info("play: {} put in the list of mods", game.mod->name);
    else log::Warning("play: {} could not be put in the list of mods ({})", game.mod->name, game.mods->list.file);
}

} // namespace

void ModSettingsPreparation::BeforePlay(const InstallFacts &facts, const LaunchContext &context) {
    if (!facts.game) return;
    const InfinityProfile &game = facts.game->infinity;
    const Placeholders places = facts.Places();
    for (const SettingDefault &d : game.setting_defaults) {
        const settings::IniChange change{d.section, d.key, d.value, true};
        if (!settings::EditIniFile(places.Path(d.file), {change})) log::Warning("play: {} could not be written", d.file);
    }
    if (context.with_mod) ListOnlineMod(facts);
    // a recomp online on its own: the server picked in the launcher, where it keeps its choice
    if (!game.server_file.empty())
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
    const ModSpec::Online &online = *game.mod->online;
    const OnlineEndpoints to = choice_.For(game);
    std::vector<settings::IniChange> changes;
    auto set = [&](const std::string &key, const std::string &value, bool keep_when_empty) {
        if (key.empty() || (value.empty() && keep_when_empty)) return;
        changes.push_back({"", key, value, false});
    };
    set(online.server_key, to.server, true);
    set(online.identity_key, to.identity, to.server.empty()); // with a server: its own accounts ("") too
    set(online.beholder_key, to.beholder, false); // "": the mod's default
    set(online.store_key, "1", true);
    const auto file = places.Path(online.settings);
    if (settings::EditIniFile(file, changes))
        log::Info("play: {} online on {} ({})", game.id, to.server.empty() ? "its own choice" : to.server, to.identity.empty() ? "its provider" : to.identity);
    else
        log::Warning("play: the mod's settings ({}) could not be written", online.settings);
}

} // namespace infinity::core::games
