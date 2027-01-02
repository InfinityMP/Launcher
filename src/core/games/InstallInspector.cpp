#include "core/games/InstallInspector.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/ApprovedMods.h"
#include "core/games/JsonRead.h"
#include "core/games/Placeholders.h"
#include "core/games/PlayerFiles.h"
#include "core/games/RecompSupport.h"
#include "core/platform/Paths.h"
#include "core/settings/Ini.h"
#include "core/update/Releases.h"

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
    if (const InstallLayout *l = LayoutOf(game, facts.install); l && !l->data.empty()) {
        // a layout whose {data} its own file names (a recomp's installer): only once that file says where
        const std::string data = Placeholders(facts.install).Expand(l->data);
        if (data.find('{') == std::string::npos) facts.recorded_data = Placeholders(facts.install).Path(data);
    }
    FindData(facts);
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
        facts.set_up_in_place = facts.set_up && in_place && std::none_of(in_place->not_done.begin(), in_place->not_done.end(), [&](const std::string &f) {
            std::error_code ec;
            return fs::exists(places.Path(f), ec); // a copy whose setup was stopped has some of them
        });
    } else if (game.infinity.own || (!manifest.prepare && !game.manifest.prepare && !(own && !own->done.empty()))) { // (own: a setup that never says it is done)
        facts.set_up = facts.installed; // a recomp that builds nothing: unpacked, it plays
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
        if (!OwnMod(*game.infinity.mod)) {
            facts.mod_away = fs::is_directory(AwayFolder(facts), ec);
            if (auto record = ReadApprovedRecord(AwayFolder(facts))) facts.mod_away_sha256 = std::move(record->sha256);
        }
        if (facts.mod_installed) {
            if (const std::string text = ReadText(dir / "mod.json"); !text.empty()) {
                const json::Doc doc(text);
                facts.mod_version = json::Str(doc.Root(), "version");
            }
            // what another author's mod says of its own version is only their word
            if (!OwnMod(*game.infinity.mod))
                if (auto record = ReadApprovedRecord(dir)) facts.mod_sha256 = std::move(record->sha256), facts.mod_version = std::move(record->version);
        }
    }
}

} // namespace

bool VersionNewer(const std::string &a, const std::string &b) {
    auto numbers = [](const std::string &v) { // what a file says before them ("mkw-recomp 0.1.26") left out
        const size_t digit = v.find_first_of("0123456789");
        return digit == std::string::npos ? std::string_view() : std::string_view(v).substr(digit);
    };
    return update::CompareVersions(numbers(a), numbers(b)) > 0;
}
bool ModNeedsInstall(const InstallFacts &facts) {
    if (!facts.game || !facts.game->infinity.mod || !OwnMod(*facts.game->infinity.mod)) return false;
    if (!facts.mod_installed) return true;
    if (facts.mod_held) return false;
    const std::string &pinned = facts.game->infinity.mod->version;
    return facts.mod_version.empty() || VersionNewer(pinned, facts.mod_version);
}

namespace {

// The folder of the player the recomp plays as: the one its ini names while its folder is there, else the first's.
fs::path PlayerFolderOf(const PlayerFolder &folder, const Placeholders &places) {
    std::ifstream in(places.Path(folder.file), std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    const std::string player = settings::IniValue(text.str(), folder.key).value_or("");
    const bool number = !player.empty() && player.size() < 12 && std::all_of(player.begin(), player.end(), [](unsigned char c) { return std::isdigit(c); });
    if (number) {
        const fs::path own = Placeholders(places).Set("player", player).Path(folder.folder);
        std::error_code ec;
        if (fs::is_directory(own, ec)) return own;
    }
    return places.Path(folder.first);
}

} // namespace

void GiveFiles(InstallFacts &facts, const fs::path &copy, const InputPaths &others) {
    if (!facts.game || !facts.game->infinity.own) return;
    facts.given = others;
    if (!copy.empty()) facts.given["game"] = copy;
    std::error_code ec;
    std::erase_if(facts.given, [&](const auto &file) { return !fs::exists(file.second, ec); });
    const auto reads = InputsReadAtStart(facts.Manifest());
    facts.wants_files = std::any_of(reads.begin(), reads.end(), [&](const ManifestInput *in) { return !in->optional && !facts.given.contains(in->id); });
}

Placeholders InstallFacts::Places() const {
    Placeholders places(install, Paths());
    for (const auto &[id, file] : given) places.Input(id, file);
    places.BuildFor(windows_build);
    if (!windows_appdata.empty()) places.WindowsUser(windows_appdata);
    if (game && game->infinity.player_folder)
        places.SetLazy("player_folder", [folder = *game->infinity.player_folder](const Placeholders &p) {
            return platform::ToUtf8(PlayerFolderOf(folder, p));
        });
    return places;
}

fs::path InstallFacts::Program() const { return Places().Program(Manifest().start.program); }

fs::path InstallFacts::FrontEndProgram() const {
    if (!game || game->infinity.front_end.program.empty()) return {};
    const fs::path program = Places().Program(game->infinity.front_end.program);
    std::error_code ec;
    return fs::is_regular_file(program, ec) ? program : fs::path();
}

bool InstallFacts::HasFrontEnd() const {
    if (!game) return false;
    const auto &p = game->infinity;
    return !FrontEndProgram().empty() || !p.front_end.args.empty() || !p.front_end.env.empty() || !p.play.args.empty() || !p.play.env.empty();
}

fs::path InstallFacts::ModsDir() const {
    return Places().Mods(game ? game->infinity.ModsDir() : ModSpec().mods_dir);
}

InstallFacts InspectInstall(const GameDescriptor &game, const fs::path &folder, const RecompPaths &paths, const std::string &repo) {
    InstallFacts facts;
    facts.game = &game;
    facts.install = game.infinity.own ? folder : InstallRoot(folder);
    facts.paths = paths;
    std::string error;
    // (what the folder of one of the player's own says is in its description already, if they wanted it: OwnGames::AddTo)
    if (const std::string text = game.infinity.own ? std::string() : ReadText(facts.install / "recomplauncher.json"); !text.empty())
        facts.manifest = ParseRecompManifest(text, &error);
    if (facts.manifest) {
        AdoptSettings(*facts.manifest, game.manifest), GiveGroupIcons(*facts.manifest, game.infinity.group_icons);
        // a build we support starts as our manifest says now (straight into the game), not as a copy an earlier setup
        // left in the folder says; and one whose manifest has no setup (Overbright's: its own launcher asks for the
        // game's folder) gets ours, which that start counts on
        // (one that names no repo, as OpenSmash's, is taken for the recomp its files say it is, as Fill does)
        const auto &accepted = game.infinity.accepted_repos;
        if (facts.manifest->repo.empty() || std::any_of(accepted.begin(), accepted.end(), [&](const std::string &r) { return SameRepo(r, facts.manifest->repo); })) {
            if (!game.manifest.start.program.empty()) {
                // its own program still counts after ours: the build for this system may name another (an AppImage's AppRun)
                std::vector<std::string> own = std::move(facts.manifest->start.program);
                facts.manifest->start = game.manifest.start;
                auto &programs = facts.manifest->start.program;
                for (std::string &p : own)
                    if (std::find(programs.begin(), programs.end(), p) == programs.end()) programs.push_back(std::move(p));
            }
            if (!facts.manifest->prepare) facts.manifest->prepare = game.manifest.prepare;
            else if (facts.manifest->prepare->done.empty() && game.manifest.prepare) // it never says when its setup is finished
                facts.manifest->prepare->done = game.manifest.prepare->done;
        }
    }
    else if (!game.infinity.own) facts.repo = repo;
#if !defined(_WIN32)
    // which system's build: as the package unpacked here said; an install without that word (Recomp Launcher's, or one
    // from before it) is a Windows build when the program its start names with ".exe" is there (it runs through Proton)
    std::string marker = ReadText(facts.install / kBuildMarker);
    while (!marker.empty() && std::isspace(static_cast<unsigned char>(marker.back()))) marker.pop_back();
    if (!marker.empty()) {
        facts.windows_build = marker.starts_with("windows");
    } else {
        std::error_code ec;
        // (with both, as a mod bringing every system's program leaves them, a Windows build: no other was made before)
        const fs::path program = Placeholders(facts.install, facts.Paths()).BuildFor(true).Program(facts.Manifest().start.program);
        std::string ext = platform::ToUtf8(program.extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        facts.windows_build = ext == ".exe" && fs::is_regular_file(program, ec);
    }
#endif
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
