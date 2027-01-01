#include "core/games/PlayPlaces.h"

#include <algorithm>
#include <optional>

#include "core/games/GameSettings.h"

namespace infinity::core::games {

namespace {

// The setting that picks the server, alone with its file: no other file of the game's is read or written.
struct Picker {
    RecompManifest only;
    std::vector<std::string> text_keys;
    Placeholders places;

    static std::optional<Picker> Of(const InstallFacts &facts) {
        if (!facts.game || !facts.installed || !facts.game->infinity.other_servers) return std::nullopt;
        const std::string &since = facts.game->infinity.other_servers->since; // the options are the newest version's, whichever is installed
        if (!since.empty() && !facts.version.empty() && VersionNewer(since, facts.version)) return std::nullopt;
        const RecompManifest &all = facts.Manifest();
        const auto setting = std::find_if(all.settings.begin(), all.settings.end(), [&](const ManifestSetting &s) { return s.id == facts.game->infinity.other_servers->setting; });
        const ManifestConfig *config = setting == all.settings.end() ? nullptr : all.Config(setting->in);
        if (!config) return std::nullopt;
        Picker p{{}, facts.game->infinity.text_keys, facts.Places()};
        p.only.settings = {*setting}, p.only.config = {*config};
        return p;
    }
    const ManifestSetting &Setting() const { return only.settings.front(); }
    // The choice that sets value; -1 none.
    int Choice(const std::string &value) const {
        const auto &choices = Setting().choices;
        const auto it = std::find_if(choices.begin(), choices.end(), [&](const ManifestChoice &c) {
            return std::any_of(c.set.begin(), c.set.end(), [&](const auto &kv) { return kv.second == value; });
        });
        return it == choices.end() ? -1 : static_cast<int>(it - choices.begin());
    }
    std::optional<GameSettings> Load(std::string *error) const { return GameSettings::Load(only, places, text_keys, error); }
};

} // namespace

std::vector<PlayPlace> PlacesOf(const InstallFacts &facts) {
    std::vector<PlayPlace> out;
    const auto picker = Picker::Of(facts);
    const auto settings = picker ? picker->Load(nullptr) : std::nullopt;
    if (!settings) return out;
    const std::vector<SettingView> views = settings->Views();
    const int now = views.empty() ? -1 : views.front().choice;
    for (const OtherServers::Server &s : facts.game->infinity.other_servers->list)
        if (const int choice = picker->Choice(s.value); choice >= 0) out.push_back({s, choice == now});
    return out;
}

bool PlayAt(const InstallFacts &facts, const std::string &value, std::string *error) {
    const auto picker = Picker::Of(facts);
    const int choice = picker ? picker->Choice(value.empty() ? facts.game->infinity.other_servers->infinity : value) : -1;
    if (choice < 0) {
        if (error) *error = "this version of the game has no such choice";
        return false;
    }
    auto settings = picker->Load(error);
    if (!settings) return false;
    settings->Choose(picker->Setting().id, choice);
    return settings->Save(error);
}

} // namespace infinity::core::games
