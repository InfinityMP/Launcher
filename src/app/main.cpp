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
#include "app/EmbeddedData.h"
#include "app/GameComposition.h"
#include "core/config/DataLocation.h"
#include "core/games/LiveLibrary.h"
#include "core/games/adapters/OpenSmash.h"
#include "core/identity/NplnIdentity.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/platform/Restart.h"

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

// --check-manifest: the launcher's word on an app's infinity.json, against the game library it would run with.
int CheckManifest(const infinity::app::Options &options) {
    namespace games = infinity::core::games;
    std::ifstream in(options.check_manifest, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s cannot be read\n", infinity::core::platform::ToUtf8(options.check_manifest).c_str());
        return 1;
    }
    const std::string manifest{std::istreambuf_iterator<char>(in), {}};
    const auto data = infinity::core::config::ResolveDataFolder(options.data_folder, infinity::core::platform::ProgramFile().parent_path());
    std::vector<std::string> errors;
    const games::PackSet library = options.library.empty() ? games::ChoosePacks(data.folder, infinity::app::EmbeddedPacks())
                                                           : games::ReadPackFolder(options.library, &errors);
    std::string said;
    const std::string wrong = games::CheckManifest(manifest, library, INFINITY_VERSION, options.app, &said);
    if (wrong.empty()) std::printf("good: %s\n", said.c_str());
    else std::fprintf(stderr, "not good: %s\n", wrong.c_str());
    return wrong.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[]) {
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
    SetUpLogging();
    log::Info("Infinity Launcher {} starting", INFINITY_VERSION);
    log::Info("data: {}{}", infinity::core::platform::ToUtf8(options.data.folder), options.data.from.empty() ? "" : " (" + options.data.from + ")");
    if (!moved) log::Error("data: the move to its new place failed ({}); it stays where it was", move_error);
    // the game library: the folder --library names, else the newest of the one downloaded and the one built in
    namespace games = infinity::core::games;
    std::vector<std::string> library_errors;
    const games::PackSet packs = options.library.empty() ? games::ChoosePacks(options.data.folder, infinity::app::EmbeddedPacks())
                                                         : games::ReadPackFolder(options.library, &library_errors);
    for (const std::string &e : library_errors) log::Error("game library: {}", e);
    if (parsed.options.drive_template) {
        infinity::app::GameComposition composition(packs);
        std::fputs(infinity::app::DriveTemplateFor(composition.Playable()).c_str(), stdout);
        return 0;
    }
    if (!parsed.options.setup.empty()) {
        // the games and mods Infinity lists as apps join the library, as in the window
        games::ApprovedMods approved([] { return games::FetchApproved(games::ApproverIdentity()); }, options.data.folder / "approved-mods.json", games::SealKeys(),
                                     [](const std::string &app, const std::string &sha256) { return games::FetchApprovedManifest(games::ApproverIdentity(), app, sha256); },
                                     INFINITY_VERSION);
        approved.UseLibrary(&packs);
        approved.Ask();
        approved.Wait(std::chrono::seconds(15));
        const auto apps = approved.Snapshot().apps;
        const games::LiveLibrary live = games::MergeLive(packs, apps ? *apps : std::vector<games::DescribedApp>(),
                                                         games::JsonLibraryStore(options.data.folder / "library.json").Apps());
        infinity::app::GameComposition composition(live.packs, live.options);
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
        std::unique_ptr<infinity::core::settings::JsonSettingsFile> play_settings;
        std::unique_ptr<infinity::core::online::SettingsEndpoints> endpoints;
        std::shared_ptr<identity::NplnIdentityApi> identity_api;
        std::unique_ptr<identity::LauncherAccounts> accounts;
        std::unique_ptr<identity::SignInService> signin;
        std::unique_ptr<identity::FriendsService> friends;
        infinity::core::games::LaunchAdapters adapters;
        if (o.play) {
            play_settings = std::make_unique<infinity::core::settings::JsonSettingsFile>(options.data.folder / "settings.json");
            endpoints = std::make_unique<infinity::core::online::SettingsEndpoints>(*play_settings);
            identity_api = std::make_shared<identity::NplnIdentityApi>(endpoints->Identity());
            accounts = std::make_unique<identity::LauncherAccounts>(infinity::core::platform::EnvPath("INFINITY_ACCOUNTS_DIR").string());
            signin = std::make_unique<identity::SignInService>(*identity_api, accounts->store, "Infinity Launcher");
            friends = std::make_unique<identity::FriendsService>(identity_api, accounts->store, *signin, &accounts->store);
            signin->Start();
            friends->Start();
            adapters.Add("opensmash", std::make_unique<infinity::core::games::OpenSmashStart>(*friends, [s = signin.get()] { return s->Snapshot().name; }));
            composition.UseAdapters(adapters);
            composition.UseNetwork([e = endpoints.get()] { return infinity::core::online::SdkEnvironment(*e); });
        }
        composition.UseApproved(approved);
        const int code = infinity::app::RunHeadlessSetup(composition.Games(), o.setup, o.install, o.copy, o.inputs, o.accept, o.in_place, o.play, drive, o.room);
        log::Info("Infinity Launcher ends ({})", code);
        return code;
    }
    int code = 0;
    bool restart = false;
    {
        infinity::app::Application app(options, packs);
        code = app.Run();
        restart = app.WantsRestart();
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
