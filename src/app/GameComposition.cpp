#include "app/GameComposition.h"

#include <chrono>
#include <cstdio>
#include <thread>

#include "core/drive/FileDrive.h"
#include "core/games/GameCatalog.h"
#include "core/games/NspExtractor.h"
#include "core/games/RecompLauncherLibrary.h"
#include "core/games/RecompSupport.h"
#include "core/log/Log.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"
#include "core/system/HttpDownloader.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/system/Runners.h"

namespace infinity::app {

namespace fs = std::filesystem;
namespace log = core::log;
using core::games::PlaySnapshot;
using core::games::SetupSnapshot;

GameComposition::GameComposition(const core::games::PackSet &packs, core::games::ModOptions mods) {
    const fs::path data_dir = core::platform::LauncherDataDir(); // main chose it
    fs::path rl_dir = core::platform::EnvPath("INFINITY_RECOMPLAUNCHER_DIR");
    // a release candidate lists none of Recomp Launcher's games by itself: the finished launcher has them, set up for its own network
    if (rl_dir.empty() && !core::platform::Candidate()) rl_dir = core::games::RecompLauncherDataDir();
    catalog_ = std::make_unique<core::games::BuiltInCatalog>(packs.Files(), core::games::BuiltInCatalog::Pick::Playable);
    soon_ = std::make_unique<core::games::BuiltInCatalog>(packs.Files(), core::games::BuiltInCatalog::Pick::ComingSoon);
    store_ = std::make_unique<core::games::JsonLibraryStore>(data_dir / "library.json");
    library_ = std::make_unique<core::games::GameLibrary>(*catalog_, *store_, rl_dir);
    probe_ = std::make_unique<core::system::NativeSystemProbe>();
    downloader_ = std::make_unique<core::system::HttpDownloader>();
    processes_ = std::make_unique<core::system::NativeProcessLauncher>();
    mods_ = std::make_unique<core::mods::ModManager>(*downloader_, *processes_, data_dir / "downloads" / "mods");
    auto service = std::make_unique<core::games::GameService>(*library_, *probe_, *downloader_, *processes_, data_dir);
    service_ = service.get();
    service_->SetMods(std::move(mods));
    games_ = std::move(service);
}

void GameComposition::UseApproved(core::games::IApprovedMods &approved) {
    service_->SetApproved(&approved);
    approved.Ask(); // it may have a game this launcher does not know yet
}

namespace {

const char *StageName(SetupSnapshot::Stage s) {
    switch (s) {
    case SetupSnapshot::Stage::Nup: return "nup";
    case SetupSnapshot::Stage::Download: return "download";
    case SetupSnapshot::Stage::Unpack: return "unpack";
    case SetupSnapshot::Stage::Mod: return "mod";
    case SetupSnapshot::Stage::Copy: return "copy";
    case SetupSnapshot::Stage::Extract: return "extract";
    case SetupSnapshot::Stage::Build: return "build";
    case SetupSnapshot::Stage::None: break;
    }
    return "-";
}

} // namespace

std::string DriveTemplateFor(const core::games::IGameCatalog &catalog) {
    std::vector<core::drive::DriveTemplateGame> list;
    for (const core::games::GameDescriptor &d : catalog.All()) {
        core::drive::DriveTemplateGame t{d.Id(), d.Name(), {}, d.infinity.nsp_copy.has_value()};
        bool copy = false;
        for (const core::games::ManifestInput &in : d.manifest.inputs) copy = copy || in.id == "game";
        if (!copy) { // a recomp without inputs of its own still takes the copy
            core::games::ManifestInput game;
            game.id = "game", game.folder = true;
            t.inputs.push_back(game);
        }
        for (const core::games::ManifestInput &in : d.manifest.inputs) t.inputs.push_back(in);
        list.push_back(std::move(t));
    }
    return core::drive::DriveTemplate(list);
}

namespace {

// The drive's files for the setup, its progress printed: false when it has no copy of the game or they did not come.
bool FetchFromDrive(core::games::IGameService &games, const std::string &game_id, const std::string &drive, fs::path *copy,
                    core::games::InputPaths *inputs) {
    const auto *g = games.Find(game_id);
    if (!g) return false;
    core::system::HttpDownloader downloader;
    core::drive::FileDriveFetch fetch(downloader);
    core::drive::DriveRequest request;
    request.game_id = game_id;
    request.address = drive;
    request.wanted = g->facts.Manifest().inputs;
    if (games.TakesNsp(game_id)) request.nsp_inputs = core::games::NspInputs(*g->facts.game->infinity.nsp_copy);
    request.folder = games.LibraryFolder() / "File drive" / core::platform::FromUtf8(game_id);
    std::printf("checking file drive %s\n", drive.c_str());
    fetch.Fetch(request);
    using Phase = core::drive::DriveSnapshot::Phase;
    core::drive::DriveSnapshot s;
    int last = -1, last_file = 0;
    for (;;) {
        s = fetch.Snapshot();
        const int percent = s.total ? static_cast<int>(s.received * 100 / s.total) : 0;
        if (s.phase == Phase::Downloading && (percent != last || s.file != last_file)) {
            std::printf("[%3d%%] drive    %s (%d of %d)%s\n", percent, s.name.c_str(), s.file, s.files, s.retry ? " (again)" : "");
            std::fflush(stdout);
            last = percent, last_file = s.file;
        }
        if (s.phase == Phase::Ready || s.phase == Phase::NotFound || s.phase == Phase::Failed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (s.phase != Phase::Ready) {
        std::printf("file drive: %s\n", s.error.c_str());
        return false;
    }
    if (s.nsp) (*inputs)[core::games::kNspGame] = s.copy;
    else *copy = s.copy;
    for (const auto &[id, path] : s.inputs) inputs->emplace(id, path); // what the command line gave wins
    std::printf("file drive: %d file(s) in %s\n", s.files, core::platform::ToUtf8(request.folder).c_str());
    return true;
}

} // namespace

int RunHeadlessSetup(core::games::IGameService &games, const std::string &game_id, const fs::path &install, const fs::path &copy_given,
                     const core::games::InputPaths &inputs_given, const std::vector<std::string> &accept, bool accept_community, bool in_place, bool play_after,
                     const std::string &drive, const std::string &room) {
    std::string error;
    const bool added = !games.Find(game_id);
    if (added && !games.AddNew(game_id, install, &error)) {
        std::fprintf(stderr, "setup: %s\n", error.c_str());
        return 2;
    }
    auto plan = games.Plan(game_id);
    std::printf("setup %s: package %s, mod %s, build %s%s\n", game_id.c_str(), plan.package ? plan.package->name.c_str() : "-",
                plan.install_mod ? "yes" : "no", plan.build ? "yes" : "no", plan.needs_copy ? " (needs the copy)" : "");
    if (const auto *game = games.Find(game_id); game && game->facts.game->infinity.mod && !core::games::OwnMod(*game->facts.game->infinity.mod))
        if (const auto approval = games.Approval(game_id); approval.taken_back || (!approval.asset && !game->facts.mod_installed))
            std::printf("setup %s: without %s: %s\n", game_id.c_str(), game->facts.game->infinity.mod->name.c_str(),
                        approval.taken_back                                   ? "Infinity took it back"
                        : approval.phase == core::update::AskPhase::Known ? "Infinity has no version for this system"
                                                                              : "Infinity's list of versions did not come");
    if (const auto community = games.AskCommunity(game_id)) {
        const char *app = community->name.c_str(), *developer = community->developer.c_str();
        if (accept_community) {
            if (!games.AgreeToCommunity(*community)) {
                std::fprintf(stderr, "setup: the library cannot be saved\n");
                return 2;
            }
            std::printf("setup %s: %s, a community mod made by %s, at your own risk\n", game_id.c_str(), app, developer);
        } else {
            std::fprintf(stderr, "setup: %s is a community mod, made by %s, not by Infinity. We don't check it, and we take no responsibility for what it\n"
                                 "contains or does. To install it at your own risk: --accept-community\n", app, developer);
            games.DeclineCommunity(game_id);
            plan = games.Plan(game_id);
            if (const auto *there = games.Find(game_id); !there || !there->ReadyToPlay() || !plan.Empty()) { // nothing to play without it
                if (added) games.Remove(game_id);
                return 3;
            }
        }
    }
    fs::path copy = copy_given;
    core::games::InputPaths inputs = inputs_given;
    if (plan.needs_copy && copy.empty() && !inputs.contains(core::games::kNspGame) && !drive.empty() && FetchFromDrive(games, game_id, drive, &copy, &inputs))
        in_place = in_place || (!copy.empty() && games.Find(game_id)->facts.game->infinity.in_place.has_value()); // kept in the drive's folder
    if (!plan.Empty()) {
        for (const std::string &option : accept) games.AcceptTerms(game_id, option), games.ChooseExtra(game_id, option, true);
        if (const auto look = plan.build ? games.LookAtNups(game_id, copy, inputs) : std::nullopt; look && look->verdict == core::games::NupLook::Verdict::Convert) {
            for (const auto &o : look->work.outputs) std::printf("setup %s: makes %s\n", game_id.c_str(), core::platform::ToUtf8(o.file).c_str());
            for (const fs::path &f : look->work.replaced) std::printf("setup %s: then deletes %s\n", game_id.c_str(), core::platform::ToUtf8(f).c_str());
            if (std::find(accept.begin(), accept.end(), "nup") == accept.end()) {
                std::fprintf(stderr, "setup: the game needs its .nup files in another way. To make them, and delete those they replace: --accept nup\n");
                return 3;
            }
        }
        if (!games.StartSetup(game_id, copy, inputs, in_place, &error)) {
            std::fprintf(stderr, "setup: %s\n", error.c_str());
            if (error == "terms")
                for (const auto &o : games.TermsToAccept(game_id))
                    std::fprintf(stderr, "  --accept %s  %s\n    %s: %s\n", o.id.c_str(), o.label.c_str(), o.license.c_str(), o.license_url.c_str());
            return 3;
        }
        SetupSnapshot s;
        int last = -1;
        std::string last_label;
        for (;;) {
            s = games.Setup();
            const int percent = static_cast<int>(s.overall * 100);
            if (percent != last || s.label != last_label) {
                std::printf("[%3d%%] %-8s %s\n", percent, StageName(s.stage), s.label.c_str());
                std::fflush(stdout);
                last = percent, last_label = s.label;
            }
            if (s.phase != SetupSnapshot::Phase::Running) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        if (s.phase != SetupSnapshot::Phase::Done) {
            std::fprintf(stderr, "setup failed: %s %s\n", s.error_code.c_str(), s.error.c_str());
            for (const std::string &line : s.tail) std::fprintf(stderr, "  | %s\n", line.c_str());
            return 4;
        }
    }
    games.Refresh();
    const auto *g = games.Find(game_id);
    std::printf("ready to play: %s\n", g && g->ReadyToPlay() ? "yes" : "no");
    if (!play_after || !g || !g->ReadyToPlay()) return g && g->ReadyToPlay() ? 0 : 5;
    core::games::LaunchContext context;
    context.room = room;
    if (!games.Play(game_id, context, &error)) {
        std::fprintf(stderr, "play: %s\n", error.c_str());
        return 6;
    }
    PlaySnapshot p;
    bool told = false;
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        p = games.Playing();
        if (p.offline && !std::exchange(told, true))
            std::printf("play: offline: %s %s\n", p.offline->service.c_str(), p.offline->why == core::games::OfflineStart::Why::SignedOut ? "is not signed in to" : "did not answer");
    } while (p.phase == PlaySnapshot::Phase::Preparing || p.phase == PlaySnapshot::Phase::Running);
    std::printf("game ended: code %d%s %s\n", p.exit_code, p.crashed ? " (crashed)" : "", p.message.c_str());
    return p.crashed ? 7 : 0;
}

} // namespace infinity::app
