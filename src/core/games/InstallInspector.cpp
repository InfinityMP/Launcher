#include "core/games/InstallInspector.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/JsonRead.h"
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

// The other layout this install has (none: the manifest's own).
const InstallLayout *LayoutOf(const GameDescriptor &game, const fs::path &install) {
    for (const InstallLayout &l : game.infinity.layouts)
        if (HasAll(install, l.proof)) return &l;
    return nullptr;
}

// It is this game: its proof files, or another layout's.
bool IsGame(const GameDescriptor &game, const fs::path &install) { return HasAll(install, game.infinity.proof) || LayoutOf(game, install); }

void Fill(InstallFacts &facts) {
    const GameDescriptor &game = *facts.game;
    // the recomp's own setup leaves these files: its record of a finished setup and its version count with or without a
    // manifest (a manifest's list can name a file a newer setup no longer leaves)
    const InstallLayout *own = LayoutOf(game, facts.install);
    const InstallLayout *layout = facts.manifest ? nullptr : own;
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
    if (const std::string &file = own && !own->version_file.empty() ? own->version_file : game.infinity.version_file; !file.empty()) {
        std::string v = ReadText(facts.install / file);
        while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
        facts.version = v;
    }
    const Placeholders places = facts.Places();
    const RecompManifest &manifest = facts.Manifest();
    {
        std::error_code ec;
        facts.installed = fs::is_regular_file(facts.Program(), ec);
    }
    if (layout && !layout->done.empty()) {
        facts.set_up = std::all_of(layout->done.begin(), layout->done.end(), [&](const std::string &f) {
            std::error_code ec;
            return fs::exists(places.Path(f), ec);
        });
    } else if (manifest.prepare && !manifest.prepare->done.empty()) {
        // done as the manifest says, or as the game's in-place setup leaves it (the copy read where it is: no romfs)
        const auto &done = manifest.prepare->done;
        const InPlaceSetup *in_place = game.infinity.in_place ? &*game.infinity.in_place : nullptr;
        auto all = [&](bool skip_not_done) {
            return std::all_of(done.begin(), done.end(), [&](const std::string &f) {
                if (skip_not_done && std::find(in_place->not_done.begin(), in_place->not_done.end(), f) != in_place->not_done.end()) return true;
                std::error_code ec;
                return fs::exists(places.Path(f), ec);
            });
        };
        facts.set_up = all(false) || (in_place && all(true));
    }
    if (!facts.set_up && own && own != layout && !own->done.empty())
        facts.set_up = std::all_of(own->done.begin(), own->done.end(), [&](const std::string &f) {
            std::error_code ec;
            return fs::exists(places.Path(f), ec);
        });
    if (game.infinity.mod) {
        std::error_code ec;
        const fs::path dir = facts.ModsDir() / game.infinity.mod->id;
        facts.mod_installed = fs::is_directory(dir, ec);
        if (facts.mod_installed) {
            if (const std::string text = ReadText(dir / "mod.json"); !text.empty()) {
                const json::Doc doc(text);
                facts.mod_version = json::Str(doc.Root(), "version");
            }
        }
    }
}

} // namespace

bool VersionNewer(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        while (i < a.size() && !std::isdigit(static_cast<unsigned char>(a[i]))) ++i;
        while (j < b.size() && !std::isdigit(static_cast<unsigned char>(b[j]))) ++j;
        unsigned long x = 0, y = 0;
        while (i < a.size() && std::isdigit(static_cast<unsigned char>(a[i]))) x = x * 10 + static_cast<unsigned long>(a[i++] - '0');
        while (j < b.size() && std::isdigit(static_cast<unsigned char>(b[j]))) y = y * 10 + static_cast<unsigned long>(b[j++] - '0');
        if (x != y) return x > y;
    }
    return false;
}

bool ModNeedsInstall(const InstallFacts &facts) {
    if (!facts.game || !facts.game->infinity.mod) return false;
    if (!facts.mod_installed) return true;
    const std::string &pinned = facts.game->infinity.mod->version;
    return facts.mod_version.empty() || VersionNewer(pinned, facts.mod_version);
}

fs::path InstallFacts::Program() const { return Places().Program(Manifest().start.program); }

fs::path InstallFacts::ModsDir() const {
    return Places().Mods(game && game->infinity.mod ? game->infinity.mod->mods_dir : ModSpec().mods_dir);
}

InstallFacts InspectInstall(const GameDescriptor &game, const fs::path &folder, const RecompPaths &paths, const std::string &repo) {
    InstallFacts facts;
    facts.game = &game;
    facts.install = InstallRoot(folder);
    facts.paths = paths;
    std::string error;
    if (const std::string text = ReadText(facts.install / "recomplauncher.json"); !text.empty())
        facts.manifest = ParseRecompManifest(text, &error);
    if (facts.manifest) AdoptGroups(*facts.manifest, game.manifest), GiveGroupIcons(*facts.manifest, game.infinity.group_icons);
    else facts.repo = repo;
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
        if (IsGame(game, install)) return InspectInstall(game, install);
    InstallFacts none;
    none.install = install;
    return none;
}

} // namespace infinity::core::games
