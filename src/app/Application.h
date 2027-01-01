#pragma once

#include <map>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>

#include "app/CommandLine.h"
#include "app/EmbeddedArt.h"
#include "app/GameComposition.h"
#include "app/Appearance.h"
#include "app/Background.h"
#include "app/FriendNotices.h"
#include "app/LobbyNotices.h"
#include "app/FirstRun.h"
#include "app/HomeLayout.h"
#include "app/InterfaceSize.h"
#include "app/Localization.h"
#include "core/drive/FileDrive.h"
#include "core/games/AppFiles.h"
#include "core/games/AppTexts.h"
#include "core/games/GameService.h"
#include "core/games/LibraryNews.h"
#include "core/games/LiveLibrary.h"
#include "core/games/NewGames.h"
#include "core/games/PlayedGames.h"
#include "core/games/LaunchAdapter.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/Seats.h"
#include "core/identity/AccountStore.h"
#include "core/identity/Friends.h"
#include "core/identity/IdentityApi.h"
#include "core/identity/SignInService.h"
#include "core/platform/OneLauncher.h"
#include "core/games/SteamGridDb.h"
#include "core/mods/ModSource.h"
#include "ui/host/SdlHost.h"
#include "ui/host/SdlInput.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/DataFolder.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/PageRegistry.h"
#include "ui/nav/PageStack.h"
#include "ui/explorer/Explorer.h"
#include "ui/media/MediaDevices.h"
#include "core/online/Endpoints.h"
#include "core/online/GameRecords.h"
#include "core/online/RoomCommunity.h"
#include "core/online/PlayerProfiles.h"
#include "core/online/PlayerReports.h"
#include "core/online/PortalApi.h"
#include "core/online/ServerChoice.h"
#include "core/online/OnlineStatus.h"
#include "core/system/Download.h"
#include "core/update/LatestReleases.h"
#include "core/update/SelfUpdate.h"
#include "ui/nav/DeviceStatus.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GamePages.h"

namespace infinity::app {

// The composition root: builds the services, registers the pages, opens the window and runs the frame loop.
class Application final : public ui::IAppControl, public ui::IDataFolder, public core::games::ILibraryNews {
  public:
    // packs: the game library under the apps Infinity lists (--library; else empty); it outlives this. one: this launcher
    // among those started over its data (null: a run of its own, a screenshot's).
    Application(Options options, const core::games::PackSet &packs, core::platform::OneLauncher *one = nullptr);
    // The process's exit code.
    int Run();

    // ui::IAppControl
    void RequestQuit() override { quit_ = true; }
    void RequestRestart() override { quit_ = restart_ = true; }
    void RequestReload(std::string_view page = {}) override {
        reload_ = true;
        if (!page.empty()) reload_page_ = std::string(page);
    }
    bool CanReload() const override;

    // ui::IDataFolder
    core::config::DataFolder Data() const override { return options_.data; }
    bool CanBePortable() const override { return core::config::CanBePortable(options_.program_dir); }
    bool MoveDataTo(core::config::DataPlace place, std::string *error) override {
        return core::config::RequestDataMove(options_.program_dir, place, options_.data.folder, error);
    }
    // The launcher asked to start again once this one is gone (main does it, after the window closed).
    bool WantsRestart() const { return restart_; }
    // That one starts in the system tray, as this one was when it ended.
    bool RestartsInTray() const { return restart_in_tray_; }
    // As it ends: a downloaded update of the launcher handed to infinity-updater (true: started; it starts the launcher
    // again when relaunch, so this one must not).
    bool HandOffUpdate(bool relaunch, const std::vector<std::string> &args) { return updates_ && updates_->HandOff(relaunch, args); }
    void ToggleFullscreen() override;
    bool IsFullscreen() const override;
    bool FullscreenOnly() const override;
    bool OpenUrl(const std::string &url) override;
    void OpenFolder(const std::string &folder) override;
    void PickFolder(const std::string &id, const std::string &title) override;
    void PickFile(const std::string &id, const std::string &title, const std::string &extensions, const std::string &beside) override;
    std::optional<std::string> TakePicked(const std::string &id) override;
    bool IsShareCopy(const std::string &path) const override;

    // core::games::ILibraryNews
    bool Others() const override;
    core::games::LibraryState State() const override;
    size_t Missing() const override { return missing_; }
    void AskAgain() override { approved_mods_->Ask(true); }

  private:
    void RegisterPages();
    void BuildGames();
    void ReloadGames();
    // packs_ and the apps Infinity lists, as the player plays them.
    std::unique_ptr<core::games::LiveLibrary> PutTogether();
    std::unique_ptr<core::games::GameWords> TheirWords(); // live_'s, as far as they are here
    void TakeWords();
    void HandleEvents();
    void Rest(uint64_t frame_began, const kit::Input &in); // until the next frame
    void OpenLobbies(const std::string &game_id); // of a game a notice was about
    void OpenInvitation(const std::string &invitation); // the one a notice was about, by ui::KeyOf
    void CloseWindow();   // its close button: into the tray, or the end
    void LookBeyond();    // each turn, the window there or not: what the tray, another start of the launcher and the games say
    std::string_view FirstPage() const;

    Options options_;
    const core::games::PackSet &packs_;                     // main's
    core::platform::OneLauncher *one_;                      // main's
    std::shared_ptr<const std::vector<core::games::DescribedApp>> merged_; // the apps live_ has
    std::unique_ptr<core::games::LiveLibrary> live_;        // the apps' games: what everything here reads its games from
    std::shared_ptr<const core::games::AppTextsByApp> worded_; // the texts words_ has
    std::unique_ptr<core::games::GameWords> words_;         // the games' words in other languages
    size_t missing_ = 0;                                    // the player's games that are not in live_
    std::filesystem::path data_dir_; // the launcher's own files: settings.json, shares.txt
    std::unique_ptr<core::settings::ISettings> settings_; // settings.json
    std::unique_ptr<core::games::PlayedGames> played_;    // when each game was last played
    std::unique_ptr<Background> background_; // the tray: made once the window is open
    std::unique_ptr<core::online::IEndpoints> endpoints_; // the Identity Provider and the Beholder
    std::unique_ptr<Localization> localization_;
    std::unique_ptr<Appearance> appearance_;
    void ApplyTheme();
    std::unique_ptr<InterfaceSize> size_; // made once the window is open (automatic reads the screen)
    std::unique_ptr<HomeLayout> home_layout_; // the same
    std::unique_ptr<FirstRun> first_run_; // whether the welcome's choices were made once
    const core::i18n::ITextCatalog &Text() const { return localization_->Text(); }
    void LanguageChanged();
    std::shared_ptr<core::identity::IIdentityApi> identity_;
    std::unique_ptr<core::identity::LauncherAccounts> accounts_;
    std::unique_ptr<core::identity::SignInService> signin_;
    std::unique_ptr<core::identity::FriendsService> friends_;
    std::unique_ptr<core::games::IApprovedMods> approved_mods_; // the apps, and which files of theirs Infinity approved
    // the games: the built-in catalog, the player's library, the machine, and what sets up and starts them
    std::unique_ptr<GameComposition> composition_;
    std::unique_ptr<core::mods::IModSource> mod_source_;          // GameBanana's mods for the Mods page
    std::unique_ptr<core::games::SteamGridDb> art_source_;         // the pictures for the player's own games
    std::unique_ptr<core::online::IServerDirectory> servers_;      // each game's servers, from the Beholder
    std::unique_ptr<core::online::IServerChoice> server_choice_;   // the one the player picked for each
    std::unique_ptr<core::games::IOnlineChoice> online_choice_;
    std::unique_ptr<core::games::IPlayPreparation> preparation_;   // the mod's settings before each start
    std::unique_ptr<core::online::ISeatApi> seat_api_;
    std::unique_ptr<core::online::SeatTaker> seats_;                // seats the launcher takes for a game (MK8-online's)
    std::unique_ptr<core::games::LaunchAdapters> adapters_;         // the recomps' additional setups for Play
    std::unique_ptr<core::games::OtherServersPlay> other_servers_;  // playing on servers that are not Infinity's
    std::unique_ptr<core::online::PortalApi> portal_;              // the network's launcher API, as the player
    std::unique_ptr<core::online::IGameCommunity> portal_community_, room_community_; // the network's, and that of games of players' own rooms
    std::unique_ptr<core::online::CommunityByGame> community_;     // each game's leaderboard and lobbies, from its own of the two
    std::unique_ptr<core::online::GameRecords> records_;           // over them: the leaderboards and careers of the games' own servers
    std::unique_ptr<core::online::IProfileSource> social_profiles_; // their social part: the Identity Provider
    std::unique_ptr<core::online::IProfileSource> profile_source_;  // with the portal's game numbers
    std::unique_ptr<core::online::IPlayerProfiles> profiles_;      // the players' profiles
    std::unique_ptr<core::online::IPlayerReports> reports_;        // the reports on them
    core::games::IGameService *games_ = nullptr;
    ui::GameSelection selection_;
    ui::SdlHost host_;
    std::unique_ptr<EmbeddedGameArt> art_; // textures: made once the window is open, gone before it closes
    std::unique_ptr<ui::IRemotePictures> pictures_; // the avatars: the same
    std::unique_ptr<ui::IArtDownloads> art_downloads_;
    // the computer's microphones, outputs and cameras, for the online options' tests (the camera's picture: a texture)
    std::unique_ptr<ui::media::IMediaDevices> media_devices_;
    std::unique_ptr<ui::media::IMicrophoneTest> microphone_test_;
    std::unique_ptr<ui::media::ICameraPreview> camera_preview_;
    std::unique_ptr<ui::IDeviceStatus> device_;     // the battery and the network, read every few seconds
    std::unique_ptr<core::online::IOnlineStatus> online_; // the network's games: who plays, on which servers
    std::unique_ptr<LobbyNotices> notices_; // null: a screenshot run
    std::unique_ptr<FriendNotices> friend_notices_;
    std::unique_ptr<core::update::IReleaseSource> releases_; // the launcher's own, on GitHub
    std::unique_ptr<core::update::LatestReleases> recomp_releases_; // the recomps', asked when a game's page opens
    std::unique_ptr<core::system::IDownloader> update_downloader_;
    std::unique_ptr<core::system::IDownloader> drive_downloader_;
    std::unique_ptr<core::drive::FileDriveFetch> drive_; // the player's file drive: a game's files for its setup
    std::unique_ptr<core::system::IDownloader> files_downloader_;
    std::unique_ptr<core::games::AppFiles> app_files_; // the apps' tools and consoles' programs
    std::unique_ptr<core::update::IUpdates> updates_;
    std::unique_ptr<core::games::INewGames> new_games_; // the games the player has not heard of
    std::unique_ptr<ui::SdlInput> input_;
    kit::Ui ui_;
    ui::PageRegistry pages_;
    ui::PageStack stack_{pages_};
    uint64_t touched_ms_ = 0; // when the player last did something
    bool woken_ = false;      // something came that the next frame need not wait for
    bool quit_ = false, restart_ = false, restart_in_tray_ = false, reload_ = false;
    std::string title_; // the window's and the tray's
    std::string reload_page_;           // RequestReload's
    bool text_input_ = false;           // the system's text input is on (a field edited in place)
    ui::SdlClipboard clipboard_;

    // the launcher's own file explorer (a drawer over the page), for every pick: never the system's dialog
    void Explore();
    std::unique_ptr<ui::FileSource> files_;
    ui::ExplorerText explorer_text_;
    ui::ExplorerState explorer_;
    std::string explorer_owner_;                               // the id the open explorer answers
    std::map<std::string, std::optional<std::string>> picked_; // id -> answer (nullopt: still open)
};

} // namespace infinity::app
