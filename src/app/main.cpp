#include <SDL3/SDL_main.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "app/Application.h"
#include "app/CommandLine.h"
#include "app/GameComposition.h"
#include "core/config/DataLocation.h"
#include "core/games/AppTexts.h"
#include "core/games/LiveLibrary.h"
#include "core/games/adapters/OpenSmash.h"
#include "core/identity/NplnIdentity.h"
#include "core/log/Log.h"
#include "core/platform/Candidate.h"
#include "core/platform/OneLauncher.h"
#include "core/platform/SteamSession.h"
#include "core/platform/Paths.h"
#include "core/online/DiscordStatus.h"
#include "core/online/ServerChoice.h"
#include "core/online/ServerDirectory.h"
#include "core/platform/Restart.h"
#include "core/update/Releases.h"

namespace {

namespace log = infinity::core::log;

void SetUpLogging() {
    auto sinks = std::make_shared<log::FanOutSink>();
    sinks->Add(std::make_shared<log::ConsoleSink>());
    if (const auto data = infinity::core::platform::LauncherDataDir(); !data.empty()) {
        auto file = std::make_shared<log::FileSink>(data / "logs" / "launcher.log");
        if (file->IsOpen()) sinks->Add(std::move(file));
    }
    log::SetSink(std::move(sinks));
}

namespace games = infinity::core::games;

// The games as the window has them: the apps Infinity lists, over the folder --library names. The list is waited for, at most
// 15 seconds; without a connection it is the last one that came.
struct Listed {
    std::unique_ptr<games::ApprovedMods> approved;
    std::vector<games::DescribedApp> apps;
    bool came = false;
};

Listed AskForGames(const std::filesystem::path &data_folder, const games::PackSet &library, games::SealCheck seals = games::Seals()) {
    Listed out;
    out.approved = games::MakeApprovedMods(data_folder, INFINITY_VERSION, true, std::move(seals));
    out.approved->UseLibrary(&library);
    out.approved->Ask();
    out.approved->Wait(std::chrono::seconds(15));
    const games::ApprovedSnapshot now = out.approved->Snapshot();
    if (now.apps) out.apps = *now.apps;
    out.came = now.phase == infinity::core::update::AskPhase::Known;
    return out;
}

games::PackSet Library(const infinity::app::Options &options, std::vector<std::string> *errors) {
    return options.library.empty() ? games::PackSet() : games::ReadPackFolder(options.library, errors);
}

// --check-manifest: the launcher's word on an app's infinity.json, against the games it would run with. Nothing is kept of the
// list where the launcher never ran.
int CheckManifest(const infinity::app::Options &options) {
    std::ifstream in(options.check_manifest, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s cannot be read\n", infinity::core::platform::ToUtf8(options.check_manifest).c_str());
        return 1;
    }
    const std::string manifest{std::istreambuf_iterator<char>(in), {}};
    const auto data = infinity::core::config::ResolveDataFolder(options.data_folder, infinity::core::platform::ProgramFile().parent_path());
    std::vector<std::string> errors;
    const games::PackSet library = Library(options, &errors);
    std::error_code ec;
    const bool ran = std::filesystem::exists(data.folder / "approved-mods.json", ec);
    const char *key = std::getenv("INFINITY_SHOT_SEAL_KEY"); // a test's list: nothing of it is installed here
    const Listed listed = AskForGames(ran && !key ? data.folder : std::filesystem::path(), library, games::Seals(key));
    std::string said;
    std::string wrong = games::CheckManifest(manifest, listed.apps, library, INFINITY_VERSION, options.app, &said);
    if (const auto texts = wrong.empty() ? games::TextsFile(manifest) : std::nullopt)
        wrong = games::CheckTexts(*texts, options.check_manifest.parent_path() / infinity::core::platform::FromUtf8(texts->name));
    if (!listed.came) std::fprintf(stderr, "Infinity's list of games did not come: checked against %s\n", listed.apps.empty() ? "no game at all" : "the last one that did");
    if (wrong.empty()) std::printf("good: %s\n", said.c_str());
    else std::fprintf(stderr, "not good: %s\n", wrong.c_str());
    return wrong.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[]) {
    infinity::core::platform::UseCandidate(infinity::core::update::StageOf(INFINITY_VERSION) != infinity::core::update::Stage::Final);
    std::vector<std::string> args(argv + 1, argv + argc);
    const auto parsed = infinity::app::ParseCommandLine(args);
    if (!parsed.Ok()) {
        std::fprintf(stderr, "infinity-launcher: %s\n\n%s", parsed.error.c_str(), infinity::app::Usage().c_str());
        return 2;
    }
    if (parsed.options.show_help) {
        std::fputs(infinity::app::Usage().c_str(), stdout);
        return 0;
    }
    if (parsed.options.show_version) {
        std::printf("Infinity Launcher %s\n", INFINITY_VERSION);
        return 0;
    }
    if (!parsed.options.check_library.empty()) {
        std::vector<std::string> errors;
        const auto packs = infinity::core::games::ReadPackFolder(parsed.options.check_library, &errors);
        for (const std::string &e : errors) std::fprintf(stderr, "%s\n", e.c_str());
        std::printf("revision %lld: %zu games read, %zu with errors\n", static_cast<long long>(packs.Revision()), packs.Games().size(), errors.size());
        return errors.empty() ? 0 : 1;
    }
    if (!parsed.options.check_manifest.empty()) return CheckManifest(parsed.options);
    // where the data is: --data-folder, INFINITY_DATA_DIR, infinity.ini beside the launcher, else the user's folder; a
    // move Settings asked for happens now, before anything is opened there
    namespace config = infinity::core::config;
    auto options = parsed.options;
    options.program_dir = infinity::core::platform::ProgramFile().parent_path();
    config::EnsureDataIni(options.program_dir); // made when missing, completed when older: never reset
    options.data = config::ResolveDataFolder(options.data_folder, options.program_dir);
    std::string move_error;
    std::filesystem::path stayed;
    const bool moved = options.data.fixed || config::FinishDataMove(options.program_dir, {}, &move_error, &stayed);
    if (!moved && !stayed.empty()) options.data.folder = stayed; // this run keeps it where it still is
    infinity::core::platform::UseLauncherDataDir(options.data.folder);
    // a launcher over this data already, its window in the tray perhaps: that one shows, and this start ends
    std::unique_ptr<infinity::core::platform::OneLauncher> one;
    const bool windowed = !options.drive_template && options.setup.empty() && options.screenshot.empty() && options.page.empty();
    if (windowed && !infinity::core::platform::CurrentSteamSession().Console()) { // the Deck's Game Mode shows what it starts, whatever else runs
        one = std::make_unique<infinity::core::platform::OneLauncher>(options.data.folder);
        if (!one->First() && (options.tray || one->CallTheOther())) return 0;
    }
    SetUpLogging();
    log::Info("Infinity Launcher {} starting", INFINITY_VERSION);
    log::Info("data: {}{}", infinity::core::platform::ToUtf8(options.data.folder), options.data.from.empty() ? "" : " (" + options.data.from + ")");
    if (!moved) log::Error("data: the move to its new place failed ({}); it stays where it was", move_error);
    // the games are the apps Infinity lists, over the folder --library names
    std::vector<std::string> library_errors;
    const games::PackSet packs = Library(options, &library_errors);
    for (const std::string &e : library_errors) log::Error("game library: {}", e);
    if (parsed.options.drive_template || !parsed.options.setup.empty()) {
        const Listed listed = AskForGames(options.data.folder, packs);
        games::JsonLibraryStore store(options.data.folder / "library.json");
        const std::vector<games::LibraryEntry> entries = store.Load();
        const games::LiveLibrary live = games::MergeLive(packs, listed.apps, games::PlayedWith(store.Apps(), entries), games::AppsFromBefore(), entries);
        infinity::app::GameComposition composition(live.packs, live.options);
        if (parsed.options.drive_template) {
            std::fputs(infinity::app::DriveTemplateFor(composition.Playable()).c_str(), stdout);
            return 0;
        }
        const auto &o = parsed.options;
        // the file drive: the one named, else the one in the launcher's settings
        std::string drive = infinity::core::drive::DriveAddress(o.drive);
        if (drive.empty() && o.drive.empty()) {
            infinity::core::settings::JsonSettingsFile settings(options.data.folder / "settings.json");
            drive = infinity::core::online::SettingsEndpoints(settings).FileDrive();
        }
        // --play starts online as the window's Play does, signed in as the player is on this computer (the adapters
        // that need nothing but the sign-in)
        namespace identity = infinity::core::identity;
        namespace online = infinity::core::online;
        std::unique_ptr<infinity::core::settings::JsonSettingsFile> play_settings;
        std::unique_ptr<infinity::core::online::SettingsEndpoints> endpoints;
        std::shared_ptr<identity::NplnIdentityApi> identity_api;
        std::unique_ptr<identity::LauncherAccounts> accounts;
        std::unique_ptr<identity::SignInService> signin;
        std::unique_ptr<identity::FriendsService> friends;
        std::unique_ptr<online::BeholderDirectory> servers;
        std::unique_ptr<online::SettingsServerChoice> server_choice;
        std::unique_ptr<online::PlayerOnlineChoice> online_choice;
        infinity::core::games::LaunchAdapters adapters;
        std::unique_ptr<infinity::core::games::OtherServersPlay> other_servers;
        if (o.play) {
            play_settings = std::make_unique<infinity::core::settings::JsonSettingsFile>(options.data.folder / "settings.json");
            endpoints = std::make_unique<infinity::core::online::SettingsEndpoints>(*play_settings);
            identity_api = std::make_shared<identity::NplnIdentityApi>(endpoints->Identity());
            accounts = std::make_unique<identity::LauncherAccounts>(infinity::core::platform::AccountsDir());
            signin = std::make_unique<identity::SignInService>(*identity_api, accounts->store, "Infinity Launcher");
            friends = std::make_unique<identity::FriendsService>(identity_api, accounts->store, *signin, &accounts->store);
            signin->Start();
            friends->Start();
            servers = std::make_unique<online::BeholderDirectory>(*endpoints);
            server_choice = std::make_unique<online::SettingsServerChoice>(*play_settings);
            online_choice = std::make_unique<online::PlayerOnlineChoice>(*server_choice, *servers, *endpoints);
            adapters.Add("opensmash", std::make_unique<infinity::core::games::OpenSmashStart>(*online_choice, *friends, [s = signin.get()] { return s->Snapshot().name; }));
            other_servers = infinity::core::games::OtherServersPlay::Of(options.data.folder);
            composition.UseOtherServers(*other_servers);
            composition.UseAdapters(adapters);
            composition.UseNetwork([e = endpoints.get()] { return infinity::core::online::SdkEnvironment(*e); });
            composition.UseChoices([s = play_settings.get()] { return infinity::core::online::DiscordStatus(*s).Environment(); });
        }
        composition.UseApproved(*listed.approved);
        const int code = infinity::app::RunHeadlessSetup(composition.Games(), o.setup, o.install, o.copy, o.inputs, o.accept, o.accept_community, o.in_place, o.play, drive, o.room);
        log::Info("Infinity Launcher ends ({})", code);
        return code;
    }
    int code = 0;
    bool restart = false;
    std::erase(args, "--tray"); // started again, it opens its window, unless it ended in the tray
    {
        infinity::app::Application app(options, packs, one.get());
        code = app.Run();
        one.reset(); // from here on another one may start: this one has no window, and may wait for a game to end
        restart = app.WantsRestart();
        if (app.RestartsInTray()) args.push_back("--tray");
        // an update downloaded: infinity-updater installs it once this process ends (and starts the launcher again)
        if (app.HandOffUpdate(restart, args)) restart = false;
    } // the window closed, the services stopped
    log::Info("Infinity Launcher ends ({})", code);
    if (restart) infinity::core::platform::RestartSelf(args);
    // A request may still be on its way, to a server that takes its time: it ends with the process, and before anything it
    // uses is taken down under it.
    std::fflush(nullptr);
    std::_Exit(code);
}
