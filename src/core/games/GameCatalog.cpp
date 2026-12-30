#include "core/games/GameCatalog.h"

#include <algorithm>
#include <cctype>

#include "core/games/RecompSupport.h"
#include "core/log/Log.h"

namespace infinity::core::games {

bool SameRepo(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

const GameDescriptor *IGameCatalog::Find(std::string_view id) const {
    for (const GameDescriptor &g : All())
        if (g.Id() == id) return &g;
    return nullptr;
}

const GameDescriptor *IGameCatalog::FindByRepo(std::string_view repo) const {
    // the recomp a game is installed with is that game's, whoever else says that theirs came from it
    for (const GameDescriptor &g : All())
        if (!g.infinity.own && SameRepo(RecompRepo(g.infinity), repo)) return &g; // one of the player's own names none there is
    for (const GameDescriptor &g : All()) {
        if (g.infinity.own) continue;
        for (const std::string &r : g.infinity.accepted_repos)
            if (SameRepo(r, repo)) return &g;
        for (const std::string &r : g.infinity.known_repos)
            if (SameRepo(r, repo)) return &g;
    }
    return nullptr;
}

BuiltInCatalog::BuiltInCatalog(const std::vector<GameFiles> &files, Pick pick) {
    for (const GameFiles &f : files) {
        std::string error;
        auto profile = ParseInfinityProfile(f.infinity_json, &error);
        if (!profile) {
            errors_.push_back("infinity.json: " + error);
            continue;
        }
        if (pick != Pick::All && (profile->held || (profile->stage == GameStage::Soon) != (pick == Pick::ComingSoon))) continue;
        auto manifest = ParseRecompManifest(f.recomplauncher_json, &error);
        if (!manifest) {
            errors_.push_back(profile->id + "/recomplauncher.json: " + error);
            continue;
        }
        if (profile->key_bindings) AddOptions(*manifest, *profile->key_bindings);
        if (profile->options) AddOptions(*manifest, *profile->options);
        GiveGroupIcons(*manifest, profile->group_icons);
        games_.push_back({std::move(*profile), std::move(*manifest), std::string(f.recomplauncher_json)});
    }
    for (const std::string &e : errors_) log::Error("games: {}", e);
}

} // namespace infinity::core::games
