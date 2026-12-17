#include "core/games/PlayPreparation.h"

#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/settings/Ini.h"

namespace infinity::core::games {

void ModSettingsPreparation::BeforePlay(const InstallFacts &facts, const LaunchContext &context) {
    if (!facts.game) return;
    const InfinityProfile &game = facts.game->infinity;
    const Placeholders places = facts.Places();
    for (const SettingDefault &d : game.setting_defaults) {
        const settings::IniChange change{d.section, d.key, d.value, true};
        if (!settings::EditIniFile(places.Path(d.file), {change})) log::Warning("play: {} could not be written", d.file);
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
