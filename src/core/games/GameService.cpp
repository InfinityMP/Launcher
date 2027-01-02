#include "core/games/GameService.h"

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>
#include <system_error>
#include <utility>

#include "core/games/NspExtractor.h"
#include "core/games/NupLayout.h"
#include "core/games/RecompSupport.h"
#include "core/games/Uninstall.h"
#include "core/log/Log.h"
#include "core/mods/ModList.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

// Why a game cannot be started or set up with its data as it is: "data-choice" (several folders hold saves and the
// player has not said which are theirs), "data-missing" (its folder is not there), "" nothing.
const char *DataProblem(const InstallFacts &facts) {
    if (facts.saves_places.size() > 1) return "data-choice";
    return MissingData(facts).empty() ? "" : "data-missing";
}

// The free space a setup needs: the copy into the install, or less when the game can read it where it is.
uint64_t DiskNeed(const GameDescriptor &game, bool in_place) {
    if (in_place && game.infinity.in_place) return game.infinity.in_place->disk_bytes;
    return game.infinity.disk_bytes;
}

// The free space where folder is (or would be made): its nearest existing parent's disk. UINT64_MAX when unknown.
// The disk of folder (or of its nearest existing parent); nothing when it cannot be asked.
std::optional<fs::space_info> SpaceOf(fs::path folder) {
    std::error_code ec;
    folder = fs::absolute(folder, ec);
    while (!folder.empty() && !fs::exists(folder, ec)) {
        if (folder == folder.parent_path()) break;
        folder = folder.parent_path();
    }
    const auto space = fs::space(folder, ec);
    if (ec) return std::nullopt;
    return space;
}

uint64_t FreeBytes(fs::path folder) {
    const auto space = SpaceOf(std::move(folder));
    return space ? space->available : UINT64_MAX;
}

// The options of the game's setup for a build of that platform, as Infinity's manifest lists them.
std::vector<ManifestOption> SetupOptions(const GameDescriptor &game, Platform platform) {
    std::vector<ManifestOption> out;
    if (!game.manifest.prepare) return out;
    for (const ManifestOption &o : game.manifest.prepare->options)
        if (o.For(platform == Platform::WindowsX64 ? "windows" : "linux")) out.push_back(o);
    return out;
}

// The player's choice of an optional part, else what the recomp starts it as.
bool Wanted(const LibraryEntry &entry, const ManifestOption &o) {
    const auto it = entry.extras.find(o.id);
    return it == entry.extras.end() ? o.on : it->second;
}

// Accepted, and the license is still the one that was.
bool Accepted(const LibraryEntry &entry, const ManifestOption &o) {
    const auto it = entry.accepted.find(o.id);
    return it != entry.accepted.end() && it->second == o.license_url;
}

fs::path Normal(const fs::path &p) {
    std::error_code ec;
    const fs::path abs = fs::absolute(p, ec);
    return (ec ? p : abs).lexically_normal();
}

// p inside folder (or folder itself)
bool Inside(const fs::path &p, const fs::path &folder) {
    const fs::path rel = Normal(p).lexically_relative(Normal(folder));
    return !rel.empty() && *rel.begin() != "..";
}

// p moved with from to to: the same place under to
fs::path Rebased(const fs::path &p, const fs::path &from, const fs::path &to) {
    if (p.empty() || !Inside(p, from)) return p;
    const fs::path rel = Normal(p).lexically_relative(Normal(from));
    return rel == "." ? to : (to / rel).lexically_normal();
}

uint64_t FolderBytes(const fs::path &folder) {
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    return total;
}

// A copy's size: a file's, or all a folder holds.
uint64_t CopyBytes(const fs::path &copy) {
    std::error_code ec;
    if (!fs::is_regular_file(copy, ec)) return FolderBytes(copy);
    const uint64_t size = fs::file_size(copy, ec);
    return ec ? 0 : size;
}

// A game's folder moved: its entry, and the player's places that were inside it, follow.
void Rebase(LibraryEntry &e, const fs::path &from, const fs::path &to) {
    e.install = to;
    e.copy = Rebased(e.copy, from, to);
    e.paths.program = Rebased(e.paths.program, from, to);
    e.paths.mods = Rebased(e.paths.mods, from, to);
    e.paths.data = Rebased(e.paths.data, from, to);
}

// A game's folder moved, its copy of the game in it: the files its setup wrote that copy's place in follow it.
void RepointCopy(const InstallFacts &facts, const fs::path &from, const fs::path &to) {
    for (const std::string &name : facts.game->infinity.copy_named_in) {
        const fs::path file = facts.Places().Path(name);
        std::ifstream in(file, std::ios::binary);
        if (!in) continue;
        std::ostringstream read;
        read << in.rdbuf();
        in.close();
        std::string text = read.str();
        const std::string old = platform::ToUtf8(from / "game-files"), now = platform::ToUtf8(to / "game-files");
        size_t found = 0;
        for (size_t at = text.find(old); at != std::string::npos; at = text.find(old, at + now.size())) text.replace(at, old.size(), now), ++found;
        if (!found) continue;
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
        if (!out) log::Error("library: {} could not be written; {} has its copy elsewhere now", platform::ToUtf8(file), facts.game->Id());
    }
}

} // namespace
GameService::GameService(GameLibrary &library, system::ISystemProbe &probe, system::IDownloader &downloader,
                         system::IProcessLauncher &processes, fs::path data_dir)
    : library_(library), probe_(probe), system_(probe.Scan()), host_(CurrentHost(system_)), data_dir_(std::move(data_dir)),
      setup_(downloader, processes), play_(processes), task_(processes) {
    log::Info("system: {}, {} threads, AVX2 {}, {} runner(s)", system_.os, system_.threads, system_.avx2 ? "yes" : "no",
              system_.runners.size());
    library_.Refresh();
    // what Recomp Launcher installed shows on Home at once; anything it needs (the mod, a swap) is asked on its page
    const std::vector<FoundInstall> found = library_.Found();
    for (const FoundInstall &f : found) {
        if (f.taken_off) continue; // the player's to add again, from Add a game
        log::Info("library: {} found in Recomp Launcher at {}", f.game->Id(), platform::ToUtf8(f.facts.install));
        AddFound(f, nullptr);
    }
}

// The copies from a share an earlier run left: what a setup that never finished was given stays for its next try (it
// may be tens of GB over the network), the rest goes.
void GameService::ClearShareCopies() {
    std::error_code ec;
    std::vector<fs::path> left;
    for (auto it = fs::directory_iterator(data_dir_ / "cache" / "shares", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) left.push_back(it->path());
    if (left.empty()) return;
    std::vector<const LibraryEntry *> unfinished; // or of a game that is not described now: nobody can tell
    for (const LibraryEntry &e : library_.Entries())
        if (const LibraryGame *game = library_.Find(e.game_id); !e.hidden && !(game && game->facts.set_up)) unfinished.push_back(&e);
    for (const LibraryEntry &e : library_.Aside())
        if (!e.hidden && !InspectAside(e).facts.set_up) unfinished.push_back(&e);
    for (const fs::path &copy : left) {
        const bool wanted = std::any_of(unfinished.begin(), unfinished.end(), [&](const LibraryEntry *e) {
            return (!e->copy.empty() && system::PathWithin(e->copy, copy)) ||
                   std::any_of(e->inputs.begin(), e->inputs.end(), [&](const auto &in) { return system::PathWithin(in.second, copy); });
        });
        if (!wanted) fs::remove_all(copy, ec), ec.clear();
    }
}

GameService::AsideInstall GameService::InspectAside(const LibraryEntry &entry) const {
    AsideInstall out;
    for (const ModOption &o : ModsOf(entry.game_id)) {
        if (o.app != entry.aside) continue;
        out.catalog = std::make_unique<BuiltInCatalog>(std::vector<GameFiles>{o.files});
        if (const GameDescriptor *game = out.catalog->Find(entry.game_id)) out.facts = InspectInstall(*game, entry.install, entry.paths);
    }
    return out;
}

fs::path GameService::NewInstallDir(std::string_view game_id) const {
    const GameDescriptor *game = Catalog().Find(game_id);
    return game ? library_.NewInstallDir(*game) : fs::path();
}

SetupPlan GameService::Plan(std::string_view game_id) const {
    const LibraryGame *g = library_.Find(game_id);
    if (!g) return {};
    // no program yet (a new install, or one stopped before its package was unpacked): a fresh one
    const bool fresh = !g->facts.installed;
    const auto chosen = chosen_.find(game_id);
    const auto chosen_mod = chosen_mods_.find(game_id);
    const ReleaseAsset *mod = chosen_mod == chosen_mods_.end() ? nullptr : &chosen_mod->second.asset;
    const ReleaseAsset *package = chosen == chosen_.end() ? nullptr : &chosen->second.asset;
    std::optional<ReleaseAsset> approved;
    if (g->facts.game && g->facts.game->infinity.mod && !OwnMod(*g->facts.game->infinity.mod)) // as the list is now, not as it was chosen
        approved = ApprovedToInstall(g->facts, &g->entry, mod != nullptr), mod = approved ? &*approved : nullptr;
    const bool whole = g->facts.game && !g->facts.game->infinity.app.empty();
    if (!package && g->facts.game) package = NewerApproved(g->facts, g->entry);
    SetupPlan plan = PlanSetup(g->facts, host_, fresh, package, mod);
    if (whole && !package && plan.package && !ApprovalOf(g->facts, &g->entry).asset) { // only a version the player chose goes unchecked
        if (fresh || plan.swap) plan.blocker = "not-approved";
        else plan.package = nullptr, plan.update = false;
    }
    const bool anew = g->entry.package.empty() && g->entry.origin == LibraryEntry::Origin::Infinity; // not one whose files are away
    if (fresh && anew && !UsedBuiltHere(game_id)) plan.blocker = "no-linux";
    if (g->facts.game && g->facts.installed && g->SetupDue()) {
        const auto &prepare = g->facts.Manifest().prepare;
        const InfinityProfile &profile = g->facts.game->infinity;
        plan.needs_copy = plan.needs_copy || !(prepare && prepare->keeps_copy);
        plan.check = (plan.check || !plan.build) && !profile.update_rebuilds && !(profile.mod && profile.mod->needs_rebuild);
        plan.build = true;
    }
    if (rebuilds_.contains(game_id) && g->facts.installed) { // from the files given anew
        plan.needs_copy = true, plan.check = false;
        (g->facts.game && g->facts.game->infinity.own && !g->facts.Manifest().prepare ? plan.pick_files : plan.build) = true;
    }
    if (plan.blocker.empty() && plan.package && FreeBytes(g->facts.install) < DiskNeed(*g->facts.game, true)) plan.blocker = "disk-space";
    return plan;
}

SetupPlan GameService::PlanFresh(std::string_view game_id) const {
    const GameDescriptor *game = Catalog().Find(game_id);
    if (!game) return {};
    InstallFacts facts;
    facts.game = game;
    facts.install = library_.NewInstallDir(*game);
    const std::optional<ReleaseAsset> approved = ApprovedToInstall(facts, nullptr, false);
    SetupPlan plan = PlanSetup(facts, host_, true, nullptr, approved ? &*approved : nullptr);
    if (!game->infinity.app.empty() && plan.package && !ApprovalOf(facts, nullptr).asset) plan.blocker = "not-approved";
    if (!UsedBuiltHere(game_id)) plan.blocker = "no-linux";
    return plan;
}

ModApproval GameService::ApprovalOf(const InstallFacts &facts, const LibraryEntry *entry) const {
    ModApproval out;
    if (!approved_ || !facts.game) return out;
    const InfinityProfile &profile = facts.game->infinity;
    if (profile.app.empty() && (!profile.mod || OwnMod(*profile.mod))) return out;
    const ApprovedSnapshot now = approved_->Snapshot();
    out.phase = now.phase;
    if (!now.list) return out;
    if (!profile.app.empty()) { // a whole recomp: the package it is described with, as long as today's list has it
        const ApprovedBuild *build = now.list->Of(profile.app);
        const ReleaseAsset *package = ChoosePackage(profile, host_, nullptr);
        if (build && package && build->Has(package->sha256) && !now.list->About(profile.app, package->sha256)) out.asset = *package;
        if (entry && facts.installed && !entry->package_sha256.empty())
            if (const TakenBack *t = now.list->About(profile.app, entry->package_sha256)) out.taken_back = *t;
        return out;
    }
    const ModSpec &mod = *profile.mod;
    // the files for the build of the game that is there, or that would be
    Platform system = facts.windows_build ? Platform::WindowsX64 : host_.platform;
    if (!facts.installed) ChoosePackage(facts.game->infinity, host_, &system);
    out.asset = ApprovedAsset(mod, *now.list, system);
    if (out.asset && OlderThanTaken(facts, *out.asset)) out.asset.reset();
    // what the player has: as the library remembers it and as its folder says, which the mod itself could have rewritten
    auto about = [&](const std::string &have) { return have.empty() ? nullptr : now.list->About(mod.app, have); };
    const TakenBack *t = facts.mod_installed || facts.mod_away ? about(facts.mod_taken_sha256) : nullptr;
    if (!t && facts.mod_installed) t = about(facts.mod_sha256);
    if (!t && !facts.mod_installed && facts.mod_away && facts.mod_taken_sha256.empty()) t = about(facts.mod_away_sha256);
    if (t) out.taken_back = *t;
    return out;
}

// The recomp that the approved version of the game's app is, or was made for, where the one that is there is older.
const ReleaseAsset *GameService::NewerApproved(const InstallFacts &facts, const LibraryEntry &entry) const {
    if (!facts.installed) return nullptr;
    const InfinityProfile &profile = facts.game->infinity;
    const bool whole = !profile.app.empty();
    if (!whole && !profile.fixed) return nullptr; // the library's, which follows its repository
    const ModApproval a = ApprovalOf(facts, &entry);
    const ReleaseAsset *package = ChoosePackage(profile, host_, nullptr);
    if (!a.asset || !package || package->sha256 == entry.package_sha256 || LeftOut(facts, &entry, package->sha256)) return nullptr;
    if (entry.held && !(whole && a.taken_back)) return nullptr;
    // One this launcher did not install is the player's own, unless it is of a repository it always kept up to date. Under a
    // mod, the recomp of the mod's own author moves on by itself, and another's when the player says so.
    const std::string &repo = facts.repo.empty() ? package->repo : facts.repo;
    const bool one_author = !whole && profile.mod && SameOwner(package->repo, profile.mod->asset.repo) && SameOwner(repo, package->repo);
    if ((!whole || entry.package_sha256.empty()) && !OwnRepo(repo) && !one_author) return nullptr;
    const std::string &have = facts.version.empty() ? entry.package_version : facts.version;
    return !have.empty() && VersionNewer(profile.version, have) ? package : nullptr;
}

GameService::~GameService() {
    setup_.Stop();
    RememberSetup();
}

void GameService::Refresh() {
    RememberSetup();
    library_.Refresh();
}

void GameService::RememberSetup() {
    const SetupSnapshot setup = setup_.Snapshot();
    if (due_mod_ && setup.mod_installed) {
        tried_.erase(due_mod_->sha256); // it worked: a game added again gets it by itself
        if (const LibraryGame *g = library_.Find(due_mod_->game_id)) {
            LibraryEntry entry = g->entry;
            entry.Take(due_mod_->app, {due_mod_->sha256, due_mod_->version});
            library_.Update(entry);
        }
        due_mod_.reset();
    }
    using Phase = SetupSnapshot::Phase;
    if (due_setup_ && (setup.phase == Phase::Done || setup.phase == Phase::Failed || setup.phase == Phase::Cancelled)) {
        const DueSetup due = *std::exchange(due_setup_, std::nullopt);
        const bool done = setup.phase == Phase::Done, half = setup.package_begun && !setup.package_unpacked;
        if (done || half) tried_.erase(due.package_sha256); // one that is there in part is no game: it comes again
        if (const LibraryGame *g = library_.Find(due.game_id)) {
            LibraryEntry entry = g->entry;
            if (setup.package_unpacked && !due.recorded)
                entry.package = due.package, entry.package_sha256 = due.package_sha256, entry.package_version = due.package_version, entry.held = due.held;
            const bool changed = setup.package_begun || setup.mod_installed;
            if (done ? due.build : due.marked && !changed) entry.rebuild = false;
            if (done && due.build) entry.built = entry.package_sha256;
            library_.Update(entry);
        }
        // the files it kept may be why (gone, or moved): the next one is given the player's again
        if (setup.phase == Phase::Failed && setup.stage == SetupSnapshot::Stage::Build && due.from_kept) rebuilds_.insert(due.game_id);
    }
}

const std::vector<ModOption> &GameService::ModsOf(std::string_view game_id) const {
    static const std::vector<ModOption> none;
    const auto it = options_.find(game_id);
    return it == options_.end() ? none : it->second;
}

std::shared_ptr<const AppExtras> GameService::Extras(std::string_view game_id) const {
    const auto apps = approved_ ? approved_->Snapshot().extras : nullptr;
    if (!apps) return nullptr;
    for (const ModOption &m : ModsOf(game_id))
        if (const auto it = apps->find(m.app); m.in_use && it != apps->end()) return {apps, &it->second};
    return nullptr;
}

bool GameService::BuiltHere(std::string_view game_id) const {
    const std::vector<ModOption> &options = ModsOf(game_id);
    return host_.platform == Platform::WindowsX64 || options.empty() ? UsedBuiltHere(game_id) : std::any_of(options.begin(), options.end(), [&](const ModOption &o) { return o.BuiltFor(host_.platform); });
}

bool GameService::UsedBuiltHere(std::string_view game_id) const {
    if (host_.platform == Platform::WindowsX64) return true;
    for (const ModOption &o : ModsOf(game_id))
        if (o.in_use) return o.BuiltFor(host_.platform);
    const GameDescriptor *game = Catalog().Find(game_id);
    return !game || game->infinity.own || game->infinity.PackageFor(host_.platform);
}

const char *GameService::InUse(std::string_view game_id) const {
    const PlaySnapshot play = play_.Snapshot();
    if ((play.phase == PlaySnapshot::Phase::Preparing || play.phase == PlaySnapshot::Phase::Running) && play.game_id == game_id) return "playing";
    if (const TaskSnapshot task = task_.Snapshot(); task.phase == TaskSnapshot::Phase::Running && task.game_id == game_id) return "playing"; // a program of it
    return setup_.Snapshot().phase == SetupSnapshot::Phase::Running && setup_game_ == game_id ? "setting-up" : "";
}

bool GameService::RunTask(std::string_view game_id, std::string_view task, std::string_view choice, const fs::path &file, std::string *error) {
    const auto no = [&](const std::string &why) {
        if (error) *error = why;
        return false;
    };
    if (const std::string why = InUse(game_id); !why.empty()) return no(why);
    Refresh();
    const LibraryGame *g = library_.Find(game_id);
    if (!g || !g->facts.game) return no("unknown game");
    std::string why;
    auto spec = BuildTaskCommand(g->facts, task, choice, file, &why);
    if (!spec) return no(why);
    return task_.Start(std::move(*spec), std::string(game_id), std::string(task)) || no("busy");
}
bool GameService::PutAwayFor(const InstallFacts &facts, LibraryEntry &entry, std::string *why) {
    const auto &mod = facts.game->infinity.mod;
    if (!mod || !facts.mod_installed) return true;
    if (!PutModAway(facts, why)) return false;
    // what is not there cannot load, and a recomp that lists its mods is not asked for it
    if (const auto &mods = facts.game->infinity.mods; mods)
        if (const auto list = mods::MakeModList(mods->list, mods::ModListPath(facts))) list->Forget(mod->id);
    if (mod->needs_rebuild && facts.Manifest().prepare) entry.rebuild = true;
    log::Info("library: {}'s {} put away for another mod", entry.game_id, mod->name);
    return true;
}

bool GameService::UseApp(std::string_view game_id, const std::string &app, std::string *error) {
    const std::string id(game_id);
    const auto no = [&](const char *why) {
        if (error) *error = why;
        return false;
    };
    const std::vector<ModOption> &options = ModsOf(id);
    const auto wanted = std::find_if(options.begin(), options.end(), [&](const ModOption &o) { return o.app == app; });
    const auto now = std::find_if(options.begin(), options.end(), [](const ModOption &o) { return o.in_use; });
    if (wanted == options.end() || now == options.end()) return no("unknown game");
    if (Switching(id, error)) return false;
    if (AskCommunity(id, app)) return no("community");
    if (!library_.Find(id)) return library_.PlayWith(id, app) || no("disk"); // it is added with that one
    if (const std::string why = InUse(id); !why.empty()) return no(why.c_str());
    Refresh();
    const LibraryGame *g = library_.Find(id);
    if (!g || !g->facts.game) return no("unknown game");
    const auto away = [&](const InstallFacts &facts, LibraryEntry &entry) { // the mod there makes room for the other
        std::string why;
        if (!PutAwayFor(facts, entry, &why)) {
            log::Warning("library: {}'s mod could not be put away ({})", id, why);
            return false;
        }
        entry.mod_held.clear();
        return true;
    };
    if (wanted->recomp == now->recomp) {
        LibraryEntry entry = g->entry;
        if (!away(g->facts, entry)) return no("disk");
        ForgetRelease(id);
        return (library_.Update(entry) && library_.PlayWith(id, app)) || no("disk");
    }
    // another recomp: an install of its own, the one it had when it was played before
    LibraryEntry next;
    const LibraryEntry *had = nullptr;
    AsideInstall there;
    for (const LibraryEntry &e : library_.Aside()) {
        if (had || e.game_id != id || e.recomp != wanted->recomp || e.hidden) continue;
        there = InspectAside(e);
        if (e.aside == app || there.facts.game) had = &e; // whose mod is not known cannot make room for another
    }
    if (had) {
        next = *had;
        if (had->aside != app && !away(there.facts, next)) return no("disk");
    } else {
        const BuiltInCatalog described(std::vector<GameFiles>{wanted->files});
        const GameDescriptor *game = described.Find(id);
        if (!game) return no("unknown game");
        next.game_id = id, next.install = library_.NewInstallDir(*game, true), next.origin = LibraryEntry::Origin::Infinity, next.recomp = wanted->recomp;
    }
    // one that was only looked at leaves nothing
    std::error_code ec;
    const bool keep = g->facts.installed || g->entry.origin != LibraryEntry::Origin::Infinity || fs::exists(g->entry.install, ec);
    ForgetRelease(id);
    log::Info("library: {} is played with {} from now on, in {}", id, app, platform::ToUtf8(next.install));
    return library_.Exchange(std::move(next), app, now->app, keep) || no("disk");
}

std::optional<CommunityApp> GameService::AskCommunity(std::string_view game_id, const std::string &app) const {
    if (!app.empty()) return NotAgreed(game_id, app);
    const LibraryGame *g = library_.Find(game_id);
    // one that only builds too: what runs then is what the app says
    return !g || !g->facts.game || Plan(game_id).Empty() ? std::nullopt : NotAgreed(game_id, g->facts.game->infinity.App());
}

std::optional<CommunityApp> GameService::NotAgreed(std::string_view game_id, const std::string &app) const {
    CommunityApp out{app, {}, {}};
    // today's list, and without one the app as the game is described with it. Neither: a game library's own, in a folder
    const ApprovedSnapshot now = approved_ ? approved_->Snapshot() : ApprovedSnapshot{};
    const ApprovedBuild *build = now.list && !out.app.empty() ? now.list->Of(out.app) : nullptr;
    const std::vector<ModOption> &options = ModsOf(game_id);
    const auto option = std::find_if(options.begin(), options.end(), [&](const ModOption &o) { return o.app == out.app; });
    if (!build && option == options.end()) return std::nullopt;
    out.name = option != options.end() ? option->name : build->name;
    if (out.name.empty()) out.name = out.app;
    out.developer = build ? build->Whose() : option->developer;
    if ((build ? build->trusted : option->trusted) || library_.Agreed(out.app, out.developer)) return std::nullopt;
    return out;
}

bool GameService::AgreeToCommunity(const CommunityApp &asked) {
    if (!library_.Agree(asked.app, asked.developer)) return false;
    log::Info("library: the player agreed to {} ({}), a community mod of {}", asked.name, asked.app, asked.developer);
    return true;
}

void GameService::DeclineCommunity(std::string_view game_id) {
    if (const LibraryGame *g = library_.Find(game_id); g && g->facts.installed) {
        const SetupPlan plan = Plan(game_id);
        LibraryEntry entry = g->entry;
        entry.declined.clear();
        if (plan.package) entry.declined.push_back(plan.package->sha256);
        if (plan.mod) entry.declined.push_back(plan.mod->sha256);
        library_.Update(entry);
    }
    ForgetRelease(game_id);
}

bool GameService::LeftOut(const InstallFacts &facts, const LibraryEntry *entry, const std::string &sha256) const {
    if (tried_.contains(sha256)) return true;
    return entry && std::find(entry->declined.begin(), entry->declined.end(), sha256) != entry->declined.end() &&
           NotAgreed(entry->game_id, facts.game->infinity.App());
}

ModApproval GameService::Approval(std::string_view game_id) const {
    const LibraryGame *g = library_.Find(game_id);
    return g ? ApprovalOf(g->facts, &g->entry) : ModApproval{};
}

void GameService::AskApproved(bool again) {
    if (approved_) approved_->Ask(again);
}

std::optional<ReleaseAsset> GameService::ApprovedToInstall(const InstallFacts &facts, const LibraryEntry *entry, bool asked) const {
    if (!facts.game || !facts.game->infinity.app.empty()) return std::nullopt; // the whole recomp's is a package
    ModApproval a = ApprovalOf(facts, entry);
    const bool tried = facts.installed && a.asset && LeftOut(facts, entry, a.asset->sha256);
    if (a.asset && !asked && (tried || !TakesApproved(facts, *a.asset))) a.asset.reset();
    return a.asset;
}

bool GameService::AddNew(std::string_view game_id, const fs::path &folder, std::string *error) {
    if (!Catalog().Find(game_id)) {
        if (error) *error = "unknown game";
        return false;
    }
    if (Switching(game_id, error)) return false;
    LibraryEntry e;
    e.game_id = std::string(game_id);
    e.install = folder.empty() ? NewInstallDir(game_id) : folder;
    e.origin = LibraryEntry::Origin::Infinity;
    if (!library_.Add(std::move(e))) {
        if (error) *error = "the library cannot be saved";
        return false;
    }
    return true;
}

bool GameService::Switching(std::string_view game_id, std::string *error) const {
    if (!library_.Switched(game_id)) return false;
    if (error) *error = "setting-up";
    return true;
}

bool GameService::AddFound(const FoundInstall &found, std::string *error) {
    if (Switching(found.game->Id(), error)) return false;
    LibraryEntry e;
    e.game_id = found.game->Id();
    e.install = found.facts.install;
    e.origin = LibraryEntry::Origin::RecompLauncher;
    if (!library_.Add(std::move(e))) {
        if (error) *error = "the library cannot be saved";
        return false;
    }
    return true;
}

bool GameService::AddFolder(const fs::path &folder, std::string *game_id, std::string *error) {
    const InstallFacts facts = InspectInstall(Catalog(), folder);
    if (!facts.game) {
        if (error) *error = "not-a-game";
        return false;
    }
    if (Switching(facts.game->Id(), error)) return false;
    if (game_id) *game_id = facts.game->Id();
    LibraryEntry e;
    e.game_id = facts.game->Id();
    e.install = facts.install;
    e.origin = LibraryEntry::Origin::Folder;
    if (!library_.Add(std::move(e))) {
        if (error) *error = "the library cannot be saved";
        return false;
    }
    return true;
}

bool GameService::IsOwn(std::string_view game_id) const {
    const GameDescriptor *game = Catalog().Find(game_id);
    return game && game->infinity.own;
}

bool GameService::KeepOwn(OwnGame &game, const OwnArt &art, std::string *error) {
    const auto fail = [&](const char *why) {
        if (error) *error = why;
        return false;
    };
    std::error_code ec;
    if (game.name.empty()) return fail("own-name");
    if (!fs::is_directory(game.folder, ec)) return fail("not-a-folder");
    if (!fs::is_regular_file(game.program, ec)) { // not there: only as its setup is still to make it
        const auto manifest = game.guided ? FolderManifest(game.folder) : std::nullopt;
        if (!manifest || game.program.empty() || GuidedProgram(*manifest, game.folder) != game.program.lexically_normal()) return fail("not-a-file");
    }
    const bool added = game.id.empty();
    if (added) game.id = OwnOnes().NewId(game.name);
    LibraryEntry entry;
    for (const LibraryEntry &e : library_.Entries())
        if (e.game_id == game.id) entry = e; // what it runs with stays
    entry.game_id = game.id, entry.install = fs::absolute(game.folder).lexically_normal();
    entry.origin = LibraryEntry::Origin::Folder, entry.paths = {};
    if (OwnOnes().Save(game, art) && library_.Add(std::move(entry))) {
        log::Info("own games: {} {} ({})", game.id, added ? "added" : "changed", platform::ToUtf8(game.program));
        return true;
    }
    if (added) OwnOnes().Remove(std::exchange(game.id, {}));
    return fail("disk");
}

std::optional<OwnGame> GameService::Own(const std::string &game_id) const {
    for (const LibraryEntry &e : library_.Entries())
        if (e.game_id == game_id && IsOwn(game_id)) return OwnOnes().Read(game_id, e.install);
    return std::nullopt;
}

bool GameService::Remove(std::string_view game_id) {
    const std::string id(game_id);
    if (!library_.Remove(id)) return false;
    if (IsOwn(id)) OwnOnes().Remove(id);
    return true;
}

std::vector<fs::path> GameService::Guarded(std::string_view game_id) const {
    std::vector<fs::path> guarded = GuardedFolders(data_dir_, library_.RecompLauncherDir());
    for (const LibraryGame &g : library_.Games())
        if (g.entry.game_id != game_id) guarded.push_back(g.entry.install);
    for (const FoundInstall &f : library_.Found())
        if (f.game->Id() != game_id) guarded.push_back(f.facts.install);
    for (const LibraryEntry &e : library_.Aside()) { // the game's own too, and the copy that one was set up from
        guarded.push_back(e.install);
        if (e.game_id != game_id) continue;
        if (!e.copy.empty()) guarded.push_back(e.copy);
        if (const AsideInstall there = InspectAside(e); there.facts.game) // two builds of one recomp may have their saves in one place
            for (const fs::path &saves : FindSaves(there.facts)) guarded.push_back(saves);
    }
    return guarded;
}

std::optional<LibraryGame> GameService::ToUninstall(std::string_view game_id) const {
    if (const LibraryGame *g = library_.Find(game_id)) return *g;
    const GameDescriptor *game = Catalog().Find(game_id);
    if (!game) return std::nullopt;
    LibraryGame left;
    left.entry.game_id = game->Id();
    left.entry.install = library_.NewInstallDir(*game);
    std::error_code ec;
    if (!fs::is_directory(left.entry.install, ec) || fs::is_empty(left.entry.install, ec) || ec) return std::nullopt;
    left.facts = InspectInstall(*game, left.entry.install);
    return left;
}

bool GameService::LeftBehind(std::string_view game_id) const { return !library_.Find(game_id) && ToUninstall(game_id); }

UninstallPreview GameService::PreviewUninstall(std::string_view game_id) const {
    const std::optional<LibraryGame> g = ToUninstall(game_id);
    if (!g) return {};
    UninstallPreview preview = games::PreviewUninstall(*g, library_.FromRecompLauncher(g->entry), Guarded(game_id));
    if (const std::string why = InUse(game_id); !why.empty()) preview.blocker = why;
    return preview;
}

bool GameService::Uninstall(std::string_view game_id, const UninstallChoices &choices, std::string *error) {
    const std::string id(game_id); // the entry goes away under us
    const bool listed = library_.Find(id) != nullptr;
    if (!listed && !LeftBehind(id)) {
        if (error) *error = "unknown game";
        return false;
    }
    const UninstallPreview preview = PreviewUninstall(id);
    if (!preview.blocker.empty()) {
        if (error) *error = preview.blocker;
        return false;
    }
    const UninstallPlan plan = PlanUninstall(preview, choices, Guarded(id));
    log::Info("uninstall: {} (install {}, {} kept, {} more removed, {})", id, plan.install.empty() ? "-" : platform::ToUtf8(plan.install),
              plan.keep.size(), plan.remove.size(), plan.hide ? "hidden" : "forgotten");
    if (!CarryOut(plan, error)) return false; // still listed: the player may try again
    if (!listed) return true;
    ForgetRelease(id);
    const bool saved = plan.hide && !IsOwn(id) ? library_.Hide(id) : Remove(id);
    if (!saved && error) *error = "the library cannot be saved";
    return saved;
}

bool GameService::SetPaths(std::string_view game_id, const RecompPaths &paths, std::string *error) {
    const LibraryGame *g = library_.Find(game_id);
    if (!g) {
        if (error) *error = "unknown game";
        return false;
    }
    std::error_code ec;
    if (!paths.program.empty() && !fs::is_regular_file(paths.program, ec)) {
        if (error) *error = "not-a-file";
        return false;
    }
    for (const fs::path &dir : {paths.mods, paths.data}) {
        if (!dir.empty() && !fs::is_directory(dir, ec)) {
            if (error) *error = "not-a-folder";
            return false;
        }
    }
    auto normal = [](const fs::path &p) { return p.empty() ? p : fs::absolute(p).lexically_normal(); };
    LibraryEntry entry = g->entry;
    entry.paths = {.program = normal(paths.program), .mods = normal(paths.mods), .data = normal(paths.data)};
    if (!library_.Update(entry)) { // saved, and every folder looked at again
        if (error) *error = "the library cannot be saved";
        return false;
    }
    return true;
}

const system::IRunner *GameService::RunnerFor(const LibraryEntry &entry, Platform package_platform) {
    const bool windows_on_linux = package_platform == Platform::WindowsX64 && host_.platform != Platform::WindowsX64;
    if (!windows_on_linux) return nullptr;
    const system::RunnerInfo *pick = nullptr;
    for (const system::RunnerInfo &r : system_.runners) {
        if (r.kind == system::RunnerInfo::Kind::Native) continue;
        if (!pick) pick = &r; // the best there is
        if (r.id == entry.runner) {
            pick = &r;
            break;
        }
    }
    if (!pick) return nullptr;
    for (const auto &r : runners_)
        if (r->Info().id == pick->id) return r.get();
    auto made = probe_.MakeRunner(*pick);
    if (!made) return nullptr;
    runners_.push_back(std::move(made));
    return runners_.back().get();
}

std::string GameService::PrefixDir(std::string_view game_id) const {
    return platform::ToUtf8(data_dir_ / "prefixes" / std::string(game_id));
}

bool GameService::StartSetup(std::string_view game_id, const fs::path &copy_given, const InputPaths &others_given, bool in_place,
                             std::string *error) {
    RememberSetup();
    const LibraryGame *g = library_.Find(game_id);
    if (!g) {
        if (error) *error = "unknown game";
        return false;
    }
    if (setup_.Snapshot().phase == SetupSnapshot::Phase::Running || task_.Snapshot().phase == TaskSnapshot::Phase::Running) {
        if (error) *error = "busy";
        return false;
    }
    if (const std::string why = DataProblem(g->facts); !why.empty()) {
        if (error) *error = why;
        return false;
    }
    SetupPlan plan = Plan(game_id);
    if (!plan.blocker.empty()) {
        if (error) *error = plan.blocker;
        return false;
    }
    if (AskCommunity(game_id, {})) { // before anything of it comes, whoever asks
        if (error) *error = "community";
        return false;
    }
    // .nup files that are not as the setup wants them are joined or split by it first: from here on, copy and others are
    // the files it makes, which are not there yet
    fs::path copy = copy_given;
    InputPaths others = others_given;
    NupWork nups;
    if (plan.build)
        if (const auto look = LookAtNups(game_id, copy, others)) {
            using V = NupLook::Verdict;
            if (!look->Good()) {
                if (error) *error = look->verdict == V::NeedsBase ? "nup-base" : look->verdict == V::NeedsUpdate ? "nup-update" : look->verdict == V::OtherGame ? "nup-other" : "nup-read";
                return false;
            }
            nups = look->work;
            for (const auto &[id, file] : look->given) (id == "game" ? copy : others[id]) = file;
        }
    std::erase_if(others, [](const auto &i) { return i.first.starts_with(kNupMore); });
    InputPaths on_disk = others; // what is there now: for a file to be made, one it is made of
    for (auto &[id, file] : on_disk)
        if (nups.Makes(file)) file = nups.outputs.front().titles.front().from;
    if (plan.needs_copy && MissingInput(g->facts.Manifest(), on_disk)) { // said now, not by a build that fails
        if (error) *error = "missing";
        return false;
    }
    if (!nups.outputs.empty() && FreeBytes(nups.outputs.front().file.parent_path()) < nups.bytes) {
        if (error) *error = "nup-space";
        return false;
    }
    const auto is_file = [&](const fs::path &p) {
        std::error_code none;
        return nups.Makes(p) || fs::is_regular_file(p, none);
    };
    const auto bytes_of = [&](const fs::path &p) { return nups.Makes(p) ? nups.bytes : CopyBytes(p); };
    const auto on_network = [&](const fs::path &p) { return PathOnNetwork(nups.Makes(p) ? p.parent_path() : p); };
    std::vector<std::string> option_args;
    if (plan.build)
        for (const ManifestOption &o : SetupOptions(*g->facts.game, plan.platform)) {
            const bool on = o.Asked() ? Accepted(g->entry, o) : o.Extra() ? Wanted(g->entry, o) : o.on;
            if (on) option_args.insert(option_args.end(), o.args.begin(), o.args.end());
            else if (o.required) {
                if (error) *error = "terms";
                return false;
            }
        }
    // (one set up so elsewhere, run again without the files: else its copy would be made now)
    in_place = (in_place || (copy.empty() && others.empty() && g->facts.set_up_in_place)) && g->facts.game->infinity.in_place;
    if (plan.package && FreeBytes(g->facts.install) < DiskNeed(*g->facts.game, in_place)) {
        if (error) *error = "disk-space";
        return false;
    }
    std::error_code ec;
    SetupRequest req;
    req.game = g->facts.game;
    req.install = g->facts.install;
    req.paths = g->facts.Paths();
    req.copy = copy;
    req.others = others;
    req.choices.option_args = std::move(option_args);
    // Copied from a share only the launcher reads, into its cache. A game that reads its copy each time (always, or set
    // up in place) gets that very copy, moved into its folder; any other one's setup has taken what it needs of it, so
    // it goes once the setup is done (one that fails keeps it for the next try).
    const fs::path shares = data_dir_ / "cache" / "shares", kept = g->facts.install / "game-files";
    const bool reads_copy = g->facts.game->infinity.reads_copy || in_place;
    auto spend = [&](const fs::path &file) {
        if (system::PathWithin(file, shares)) req.spent.push_back(shares / *file.lexically_relative(shares).begin());
    };
    if (reads_copy && system::PathWithin(copy, shares)) {
        if (const auto here = SpaceOf(copy), there = SpaceOf(req.install); here && there && here->capacity != there->capacity &&
            there->available < bytes_of(copy) + (plan.package ? DiskNeed(*g->facts.game, true) : 0)) {
            if (error) *error = "disk-space"; // another disk: it is copied there
            return false;
        }
        // a file keeps its name (a package is known by it), a folder is game-files itself
        req.keep_copy = is_file(copy) ? kept / copy.filename() : kept;
    }
    spend(copy);
    for (const auto &[id, file] : others) spend(file);
    for (const fs::path &file : nups.replaced) spend(file);
    // Picked on another computer (a share open as a folder: \\server, a mapped drive, Linux's cifs, kio-fuse or GVfs):
    // the setup reads its files many times, in small pieces, which over the network takes hours. They are copied to
    // this disk first. A game that reads its copy each time keeps it in game-files; the rest goes once it is set up.
    const fs::path fetched = g->facts.install / ".infinity-share";
    if (plan.build) {
        if (!copy.empty() && req.keep_copy.empty() && on_network(copy)) {
            req.copy = reads_copy ? (is_file(copy) ? kept / copy.filename() : kept) : fetched / "copy" / copy.filename();
            req.from_share.emplace_back(copy, req.copy);
        }
        for (auto &[id, file] : req.others)
            if (on_network(file)) {
                const fs::path here = fetched / id / file.filename();
                req.from_share.emplace_back(file, here);
                file = here;
            }
        if (!req.from_share.empty()) {
            uint64_t bytes = 0;
            for (const auto &[from, to] : req.from_share) bytes += bytes_of(from);
            if (FreeBytes(req.install) < bytes + (plan.package ? DiskNeed(*g->facts.game, in_place) : 0)) {
                if (error) *error = "disk-space";
                return false;
            }
            req.spent.push_back(fetched);
            log::Info("setup: {} files picked on a share are copied to {} first", req.from_share.size(), platform::ToUtf8(req.install));
        }
    }
    // the one an earlier setup kept, which nothing reads once the game is set up from another
    if (plan.build && !req.copy.empty() && req.keep_copy.empty() && !system::PathWithin(req.copy, kept) && fs::exists(kept, ec)) req.spent.push_back(kept);
    req.in_place = in_place;
    if (plan.update) { // the chosen release: kept here while the job unpacks it
        installing_ = *plan.package;
        plan.package = &*installing_;
    }
    if (plan.mod) { // the chosen mod release: kept here while the job installs it
        installing_mod_ = *plan.mod;
        if (!OwnMod(*g->facts.game->infinity.mod)) {
            req.mod_taken_back = ApprovalOf(g->facts, &g->entry).taken_back || (g->facts.mod_away && !g->facts.mod_installed);
        }
    }
    req.package = plan.package;
    req.choices.version = plan.package ? update::TagVersion(plan.package->tag) : g->facts.version.empty() ? RecordedVersion(g->entry, g->facts.game->infinity) : g->facts.version;
    req.install_mod = plan.install_mod;
    req.mod = plan.mod ? &*installing_mod_ : nullptr;
    req.build = plan.build, req.check = plan.check;
    req.downloads = data_dir_ / "downloads";
    req.tools = data_dir_ / "tools";
    req.host = host_.platform;
    req.runner = RunnerFor(g->entry, plan.platform);
    req.prefix = PrefixDir(game_id);
    if (plan.needs_compat_runner && !req.runner) {
        if (error) *error = "no-runner";
        return false;
    }
    req.nups = std::move(nups);
    if (!setup_.Start(req)) {
        if (error) *error = "busy";
        return false;
    }
    setup_game_ = std::string(game_id);
    due_mod_.reset();
    if (req.mod && !OwnMod(*g->facts.game->infinity.mod)) {
        tried_.insert(req.mod->sha256);
        due_mod_ = DueMod{setup_game_, g->facts.game->infinity.mod->app, req.mod->sha256, update::TagVersion(req.mod->tag)};
    }
    // what the player has until the new files are there stays what the library says it is
    DueSetup due{.game_id = setup_game_, .build = plan.build, .from_kept = plan.build && copy.empty() && others.empty(), .recorded = !plan.package || !g->facts.installed, .held = g->entry.held};
    if (plan.package) due.package = plan.package->name, due.package_sha256 = plan.package->sha256, due.package_version = update::TagVersion(plan.package->tag);
    if (const InfinityProfile &p = g->facts.game->infinity; plan.package && (!p.app.empty() || p.fixed)) tried_.insert(plan.package->sha256);
    // remember the copy and the package: a later rebuild uses the same copy
    LibraryEntry entry = g->entry;
    // a copy kept in game-files is the one remembered; one copied from a share only for the setup is not: the share is
    if (!copy.empty() || !others.empty())
        entry.copy = !req.keep_copy.empty() ? req.keep_copy : system::PathWithin(req.copy, kept) ? req.copy : copy, entry.inputs = others;
    if (plan.update) { // a version the player chose is held; the latest, or one the launcher chose, lets updates come again
        const auto chosen = chosen_.find(game_id);
        due.held = chosen != chosen_.end() && chosen->second.by == ChosenBy::PlayerHeld;
    }
    if (plan.package && due.recorded) entry.package = due.package, entry.package_sha256 = due.package_sha256, entry.package_version = due.package_version, entry.held = due.held;
    // what was built before is of the files this replaces, and its own files still say "set up": the game is ready again once
    // this setup, or a later one, went through (written now: the launcher may be closed, or the computer go off, meanwhile)
    if (plan.build && (plan.package || plan.install_mod)) due.marked = !entry.rebuild, entry.rebuild = true;
    due_setup_ = std::move(due);
    if (plan.install_mod) { // the same of the online mod
        const auto chosen = plan.mod ? chosen_mods_.find(game_id) : chosen_mods_.end();
        const bool held = chosen != chosen_mods_.end() && chosen->second.by == ChosenBy::PlayerHeld;
        entry.mod_held = held ? update::TagVersion(plan.mod->tag) : std::string();
    }
    entry.in_place = in_place;
    library_.Update(entry);
    if (plan.update || plan.mod || rebuilds_.contains(game_id)) ForgetRelease(game_id); // a chosen release, or the supported one an unfinished setup takes
    return true;
}

std::vector<ManifestOption> GameService::TermsToAccept(std::string_view game_id) const {
    std::vector<ManifestOption> out;
    const LibraryGame *g = library_.Find(game_id);
    if (!g || !g->facts.game) return out;
    const SetupPlan plan = Plan(game_id);
    if (!plan.build) return out;
    for (ManifestOption &o : SetupOptions(*g->facts.game, plan.platform))
        if (o.Asked() && !Accepted(g->entry, o)) out.push_back(std::move(o));
    return out;
}

void GameService::AcceptTerms(std::string_view game_id, std::string_view option_id) {
    for (const ManifestOption &o : TermsToAccept(game_id)) {
        if (o.id != option_id) continue;
        LibraryEntry entry = library_.Find(game_id)->entry;
        entry.accepted[o.id] = o.license_url;
        library_.Update(entry);
        log::Info("setup: {}: the player accepted {} ({})", entry.game_id, o.license.empty() ? o.id : o.license, o.license_url);
        return;
    }
}

std::vector<SetupExtra> GameService::ExtrasOf(std::string_view game_id) const {
    std::vector<SetupExtra> out;
    const LibraryGame *g = library_.Find(game_id);
    if (!g || !g->facts.game) return out;
    for (ManifestOption &o : SetupOptions(*g->facts.game, Plan(game_id).platform)) {
        if (!o.Extra()) continue;
        const bool on = Wanted(g->entry, o);
        out.push_back({std::move(o), on});
    }
    return out;
}

void GameService::ChooseExtra(std::string_view game_id, std::string_view option_id, bool on) {
    for (const SetupExtra &extra : ExtrasOf(game_id)) {
        if (extra.option.id != option_id || extra.on == on) continue;
        LibraryEntry entry = library_.Find(game_id)->entry;
        entry.extras[extra.option.id] = on;
        library_.Update(entry);
        log::Info("setup: {}: {} {} from its next setup on", entry.game_id, extra.option.id, on ? "on" : "off");
        return;
    }
}

std::vector<PlayPlace> GameService::PlacesOf(std::string_view game_id) const {
    const LibraryGame *g = library_.Find(game_id);
    return g ? games::PlacesOf(g->facts) : std::vector<PlayPlace>{};
}

void GameService::PlayAt(std::string_view game_id, const std::string &place) {
    const LibraryGame *g = library_.Find(game_id);
    std::string error;
    if (g && !games::PlayAt(g->facts, place, &error)) log::Warning("{}: the server was not changed: {}", game_id, error);
}

IGameAccount *GameService::AccountOf(std::string_view game_id) const {
    if (!other_servers_) return nullptr;
    const LibraryGame *g = library_.Find(game_id);
    for (const PlayPlace &p : PlacesOf(game_id))
        if (p.on) return other_servers_->AccountOf(g->facts.game->infinity, p.server);
    return nullptr;
}

std::optional<NupLook> GameService::LookAtNups(std::string_view game_id, const fs::path &copy, const InputPaths &others) const {
    const LibraryGame *g = library_.Find(game_id);
    if (!g || !g->facts.game || !g->facts.game->infinity.nup_copy || !IsNup(copy)) return std::nullopt;
    const NupCopy &want = *g->facts.game->infinity.nup_copy;
    std::vector<fs::path> files{copy};
    for (const auto &[id, file] : others)
        if ((want.inputs.contains(id) || id.starts_with(kNupMore)) && IsNup(file)) files.push_back(file);
    NupLook look = games::LookAtNups(want, files);
    // another game was set up from one of them, and may still read it there: that one stays
    const auto used = [&](const LibraryEntry &e, const fs::path &file) {
        return e.game_id != game_id && (e.copy == file || std::any_of(e.inputs.begin(), e.inputs.end(), [&](const auto &i) { return i.second == file; }));
    };
    std::erase_if(look.work.replaced, [&](const fs::path &file) {
        return std::any_of(library_.Games().begin(), library_.Games().end(), [&](const LibraryGame &other) { return used(other.entry, file); });
    });
    return look;
}

bool GameService::TakesNsp(std::string_view game_id) const {
    const GameDescriptor *game = Catalog().Find(game_id);
    return game && game->infinity.nsp_copy && NspToolAvailable(host_.platform);
}

fs::path GameService::SharedInput(std::string_view shared) const {
    for (const LibraryGame &g : library_.Games()) {
        if (!g.facts.game || !g.facts.set_up) continue; // only a file a setup went through with
        std::vector<ManifestInput> inputs = g.facts.Manifest().inputs;
        if (const auto &nsp = g.facts.game->infinity.nsp_copy)
            for (ManifestInput &in : NspInputs(*nsp)) inputs.push_back(std::move(in));
        for (const ManifestInput &in : inputs) {
            if (in.shared != shared) continue;
            if (const auto it = g.entry.inputs.find(in.id); it != g.entry.inputs.end() && Fits(in, it->second)) return it->second;
        }
    }
    return {};
}

void GameService::Choose(ChosenReleases &releases, std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) {
    if (const auto it = releases.find(game_id); it != releases.end() && it->second.by != ChosenBy::Launcher && by == ChosenBy::Launcher) return; // the player's stays
    releases.insert_or_assign(std::string(game_id), Chosen{asset, by});
}

void GameService::ChooseRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) { Choose(chosen_, game_id, asset, by); }

void GameService::ChooseModRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) { Choose(chosen_mods_, game_id, asset, by); }

void GameService::OfferPreReleases(std::string_view game_id, bool offered) {
    const LibraryGame *g = library_.Find(game_id);
    if (!g || g->entry.pre_releases == offered) return;
    LibraryEntry entry = g->entry;
    entry.pre_releases = offered;
    library_.Update(entry);
}

void GameService::RequestRebuild(std::string_view game_id) { rebuilds_.emplace(game_id); }

void GameService::ForgetRelease(std::string_view game_id) {
    if (const auto it = rebuilds_.find(game_id); it != rebuilds_.end()) rebuilds_.erase(it);
    if (const auto it = chosen_.find(game_id); it != chosen_.end()) chosen_.erase(it);
    if (const auto it = chosen_mods_.find(game_id); it != chosen_mods_.end()) chosen_mods_.erase(it);
}

std::map<std::string, std::string> GameService::Told(const InfinityProfile &game, Platform program) const {
    std::map<std::string, std::string> env = choices_ ? choices_() : std::map<std::string, std::string>();
    if (game.sdk == Sdk::None && !platform::Candidate()) return env; // a candidate's are told its network whatever they are made with
    if (network_) env.merge(network_());
    if (program == Platform::WindowsX64 && host_.platform != Platform::WindowsX64) env.erase("INFINITY_ACCOUNTS_DIR"); // its prefix has its own
    if (game.sdk != Sdk::Netplay) return env;
    // the Infinity plugin (the SDK's), kept in <data>/netplay; the game goes without one when it is not there
    const bool windows = program == Platform::WindowsX64;
    const fs::path plugin = data_dir_ / "netplay" / (windows ? "infinity_netplay.dll" : "libinfinity_netplay.so");
    std::error_code ec;
    if (!fs::is_regular_file(plugin, ec)) return env;
    std::string path = platform::ToUtf8(plugin);
    if (windows && host_.platform != Platform::WindowsX64) { // as a Windows program through Proton or Wine sees it
        std::replace(path.begin(), path.end(), '/', '\\');
        path = "Z:" + path;
    }
    env["NETPLAY_PROVIDER"] = path;
    return env;
}

bool GameService::Play(std::string_view game_id, const LaunchContext &context, std::string *error) {
    Refresh();
    const LibraryGame *g = library_.Find(game_id);
    if (!g || !g->facts.game) {
        if (error) *error = "unknown game";
        return false;
    }
    if (const std::string why = DataProblem(g->facts); !why.empty()) {
        if (error) *error = why;
        return false;
    }
    // the program that starts decides the runner: an .exe on Linux runs through Proton/Wine
    Platform platform = host_.platform;
    if (host_.platform != Platform::WindowsX64) {
        const fs::path program = g->facts.Program();
        std::error_code ec;
        const bool native = program.extension() != ".exe" && fs::is_regular_file(program, ec);
        if (!native) platform = Platform::WindowsX64;
    }
    const system::IRunner *runner = RunnerFor(g->entry, platform);
    if (platform == Platform::WindowsX64 && host_.platform != Platform::WindowsX64 && !runner) {
        if (error) *error = "no-runner";
        return false;
    }
    if (play_.Snapshot().phase == PlaySnapshot::Phase::Preparing || play_.Snapshot().phase == PlaySnapshot::Phase::Running || task_.Snapshot().phase == TaskSnapshot::Phase::Running) {
        if (error) *error = "busy";
        return false;
    }
    const ModApproval approval = ApprovalOf(g->facts, &g->entry);
    if (approval.taken_back && !g->facts.game->infinity.app.empty()) { // its multiplayer is the recomp: there is nothing to go without
        if (error) *error = "taken-back";
        return false;
    }
    if (approval.taken_back && g->facts.mod_installed) {
        std::string why;
        if (!PutModAway(g->facts, &why)) { // never started with it
            log::Warning("play: {}'s mod was taken back and could not be put away ({})", game_id, why);
            if (error) *error = "disk";
            return false;
        }
        log::Info("play: {}'s mod was taken back: put away", game_id);
        tried_.clear(); // offered again, it comes back by itself
        library_.Refresh();
        g = library_.Find(game_id);
    }
    InstallFacts facts = g->facts;
    if (runner) facts.windows_appdata = platform::FromUtf8(runner->AppData(PrefixDir(game_id)));
    LaunchContext told = context;
    if (const auto &mod = facts.game->infinity.mod; mod && !facts.mod_installed && !OwnMod(*mod)) told.with_mod = false;
    if (preparation_) preparation_->BeforePlay(facts, told);
    told.env = Told(facts.game->infinity, platform);
    if (!play_.Play(facts, told, runner, PrefixDir(game_id))) {
        if (error) *error = "busy";
        return false;
    }
    return true;
}

// Every game installed in the library's folder (a Recomp Launcher folder or one the player picked elsewhere stays).
std::vector<LibraryMoveItem> GameService::LibraryMovePlan(const fs::path &to, uint64_t *bytes) const {
    std::vector<LibraryMoveItem> items;
    uint64_t total = 0;
    const fs::path root = GameLibrary::LibraryRoot();
    std::error_code ec;
    const auto add = [&](const LibraryEntry &e) {
        if (!Inside(e.install, root) || Normal(e.install) == Normal(root) || !fs::is_directory(e.install, ec)) return;
        items.push_back({e.game_id, Normal(e.install), Normal(to) / Normal(e.install).filename()});
        total += FolderBytes(e.install);
    };
    for (const LibraryGame &g : library_.Games()) add(g.entry);
    for (const LibraryEntry &e : library_.Aside())
        if (!e.hidden) add(e);
    if (bytes) *bytes = total;
    return items;
}

bool GameService::MoveLibrary(const fs::path &to, std::string *error) {
    auto fail = [&](const char *why) {
        if (error) *error = why;
        return false;
    };
    if (library_move_.Snapshot().phase == LibraryMoveSnapshot::Phase::Moving) return fail("busy");
    const PlaySnapshot play = play_.Snapshot();
    if (play.phase == PlaySnapshot::Phase::Preparing || play.phase == PlaySnapshot::Phase::Running) return fail("playing");
    if (setup_.Snapshot().phase == SetupSnapshot::Phase::Running) return fail("setting-up");
    const fs::path from = Normal(GameLibrary::LibraryRoot()), dest = Normal(to);
    if (dest == from) return fail("same");
    if (Inside(dest, from) || Inside(from, dest)) return fail("inside");
    uint64_t bytes = 0;
    std::vector<LibraryMoveItem> items = LibraryMovePlan(dest, &bytes);
    std::error_code ec;
    for (const LibraryMoveItem &item : items)
        if (fs::exists(item.to, ec) && !fs::is_empty(item.to, ec)) return fail("exists");
    // another disk needs room for all of it (the same one only renames)
    const auto here = SpaceOf(from), there = SpaceOf(dest);
    const bool same_disk = here && there && from.root_name() == dest.root_name() && here->capacity == there->capacity &&
                           here->free == there->free;
    if (!same_disk && FreeBytes(dest) < bytes + (512ull << 20)) return fail("disk-space");
    library_move_applied_ = false;
    if (!library_move_.Start(std::move(items), dest, bytes)) return fail("busy");
    return true;
}

LibraryMoveSnapshot GameService::LibraryMove() {
    // each game moved: the list follows it (its install, and the player's places that were inside it)
    for (const LibraryMoveItem &item : library_move_.TakeMoved()) {
        if (const LibraryGame *g = library_.Find(item.game_id); g && Normal(g->entry.install) == item.from) {
            LibraryEntry e = g->entry;
            Rebase(e, item.from, item.to);
            library_.Update(e);
            if (const LibraryGame *moved = library_.Find(item.game_id); moved && moved->facts.game) RepointCopy(moved->facts, item.from, item.to);
            continue;
        }
        const auto &aside = library_.Aside();
        const auto it = std::find_if(aside.begin(), aside.end(), [&](const LibraryEntry &e) { return Normal(e.install) == item.from; });
        if (it == aside.end()) continue;
        LibraryEntry e = *it;
        const fs::path was = e.install;
        Rebase(e, item.from, item.to);
        library_.UpdateAside(was, e);
        if (const AsideInstall moved = InspectAside(e); moved.facts.game) RepointCopy(moved.facts, item.from, item.to);
    }
    LibraryMoveSnapshot s = library_move_.Snapshot();
    if (s.phase == LibraryMoveSnapshot::Phase::Done && !library_move_applied_) {
        library_move_applied_ = true;
        library_.SetFolder(s.to);
        log::Info("library: new games go to {}", platform::ToUtf8(s.to));
    }
    return s;
}

} // namespace infinity::core::games