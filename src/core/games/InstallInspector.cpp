#include "core/games/InstallInspector.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/Placeholders.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

std::string ReadText(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

bool SameRepo(std::string a, std::string b) {
    auto lower = [](std::string &s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); }); };
    lower(a), lower(b);
    return a == b;
}

bool HasAll(const fs::path &base, const std::vector<std::string> &files) {
    std::error_code ec;
    for (const std::string &f : files)
        if (!fs::exists(base / f, ec)) return false;
    return !files.empty();
}

// {install} for folder: itself, or its parent when the player picked recompdata/.
fs::path InstallRoot(const fs::path &folder) {
    if (folder.filename() == "recompdata") return folder.parent_path();
    return folder;
}

void Fill(InstallFacts &facts) {
    const GameDescriptor &game = *facts.game;
    if (facts.manifest) facts.repo = facts.manifest->repo;
    auto in = [&](const std::vector<std::string> &repos) {
        return std::any_of(repos.begin(), repos.end(), [&](const std::string &r) { return SameRepo(r, facts.repo); });
    };
    if (facts.repo.empty()) {
        // no manifest (Star Fox, or a folder set up by hand): the files say which game; assume our recomp's
        facts.accepted = true;
    } else {
        facts.accepted = in(game.infinity.accepted_repos);
        facts.needs_swap = !facts.accepted && in(game.infinity.known_repos);
    }
    if (!game.infinity.version_file.empty()) {
        std::string v = ReadText(facts.install / game.infinity.version_file);
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
        facts.version = v;
    }
    const Placeholders places(facts.install);
    const RecompManifest &manifest = facts.Manifest();
    if (manifest.prepare) {
        std::error_code ec;
        facts.set_up = !manifest.prepare->done.empty() &&
                       std::all_of(manifest.prepare->done.begin(), manifest.prepare->done.end(),
                                   [&](const std::string &f) { return fs::exists(places.Path(f), ec); });
    }
    if (game.infinity.mod) {
        std::error_code ec;
        facts.mod_installed = fs::is_directory(places.Path(game.infinity.mod->mods_dir) / game.infinity.mod->id, ec);
    }
}

} // namespace

InstallFacts InspectInstall(const GameDescriptor &game, const fs::path &folder) {
    InstallFacts facts;
    facts.game = &game;
    facts.install = InstallRoot(folder);
    std::string error;
    if (const std::string text = ReadText(facts.install / "recomplauncher.json"); !text.empty())
        facts.manifest = ParseRecompManifest(text, &error);
    Fill(facts);
    return facts;
}

InstallFacts InspectInstall(const IGameCatalog &catalog, const fs::path &folder) {
    const fs::path install = InstallRoot(folder);
    std::string error;
    // a recomplauncher.json names its repo; without one, the game whose proof files are all there
    if (const std::string text = ReadText(install / "recomplauncher.json"); !text.empty()) {
        if (auto manifest = ParseRecompManifest(text, &error))
            if (const GameDescriptor *game = catalog.FindByRepo(manifest->repo)) return InspectInstall(*game, install);
    }
    for (const GameDescriptor &game : catalog.All())
        if (HasAll(install, game.infinity.proof)) return InspectInstall(game, install);
    InstallFacts none;
    none.install = install;
    return none;
}

} // namespace infinity::core::games
