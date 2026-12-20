#include "app/GameComposition.h"

#include <chrono>
#include <cstdio>
#include <thread>

#include "core/games/GameCatalog.h"
#include "core/games/RecompLauncherLibrary.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/HttpDownloader.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/system/Runners.h"

namespace infinity::app {

namespace fs = std::filesystem;
namespace log = core::log;
using core::games::PlaySnapshot;
using core::games::SetupSnapshot;

GameComposition::GameComposition(const core::games::PackSet &packs) {
    const fs::path data_dir = core::platform::LauncherDataDir(); // main chose it
    fs::path rl_dir = core::platform::EnvPath("INFINITY_RECOMPLAUNCHER_DIR");
    if (rl_dir.empty()) rl_dir = core::games::RecompLauncherDataDir();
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
    games_ = std::move(service);
}

namespace {

const char *StageName(SetupSnapshot::Stage s) {
    switch (s) {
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

int RunHeadlessSetup(core::games::IGameService &games, const std::string &game_id, const fs::path &install, const fs::path &copy,
                     const core::games::InputPaths &inputs, const std::vector<std::string> &accept, bool in_place, bool play_after) {
    std::string error;
    if (!games.Find(game_id) && !games.AddNew(game_id, install, &error)) {
        std::fprintf(stderr, "setup: %s\n", error.c_str());
        return 2;
    }
    const auto plan = games.Plan(game_id);
    std::printf("setup %s: package %s, mod %s, build %s%s\n", game_id.c_str(), plan.package ? plan.package->name.c_str() : "-",
                plan.install_mod ? "yes" : "no", plan.build ? "yes" : "no", plan.needs_copy ? " (needs the copy)" : "");
    if (!plan.Empty()) {
        for (const std::string &option : accept) games.AcceptTerms(game_id, option);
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
    if (!games.Play(game_id, {}, &error)) {
        std::fprintf(stderr, "play: %s\n", error.c_str());
        return 6;
    }
    PlaySnapshot p;
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        p = games.Playing();
    } while (p.phase == PlaySnapshot::Phase::Preparing || p.phase == PlaySnapshot::Phase::Running);
    std::printf("game ended: code %d%s %s\n", p.exit_code, p.crashed ? " (crashed)" : "", p.message.c_str());
    return p.crashed ? 7 : 0;
}

} // namespace infinity::app
