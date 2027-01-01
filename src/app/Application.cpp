#include "app/Application.h"

#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>

#include "core/games/adapters/Mk8Online.h"
#include "core/games/adapters/OpenSmash.h"

#include "core/system/HttpDownloader.h"

#include "app/EmbeddedArt.h"
#include "app/DeviceStatusPoller.h"
#include "app/InterfaceSize.h"
#include "app/ArtDownloads.h"
#include "app/RemotePictures.h"
#include "SteamGridDbKey.h"
#include "app/EmbeddedData.h"
#include "app/FramePace.h"
#include "app/Localization.h"
#include "core/identity/NplnIdentity.h"
#include "core/mods/GameBanana.h"
#include "core/log/Log.h"
#include "core/platform/Candidate.h"
#include "core/platform/DesktopOpen.h"
#include "core/platform/Paths.h"
#include "ui/explorer/MachineFiles.h"
#include "ui/host/DesktopLinks.h"
#include "ui/pages/AddGamePage.h"
#include "ui/pages/ChangelogPage.h"
#include "ui/pages/GalleryPage.h"
#include "ui/pages/GamePage.h"
#include "ui/pages/GameFoldersPage.h"
#include "ui/pages/GameSettingsPage.h"
#include "ui/media/SdlMedia.h"
#include "ui/pages/OnlineOptionsPage.h"
#include "ui/pages/OwnGamePage.h"
#include "ui/pages/HomePage.h"
#include "ui/pages/LauncherSettingsPage.h"
#include "ui/pages/PrivacyPage.h"
#include "ui/pages/PlayerGamePage.h"
#include "ui/pages/ProfilePage.h"
#include "ui/pages/SignInPage.h"

namespace infinity::app {

namespace log = core::log;
namespace fs = std::filesystem;

namespace {

// A screenshot run's releases: none, or INFINITY_SHOT_RELEASE's versions ("1.2.0,1.1.0-rc1,1.0.2", newest first; one
// with a "-" is a pre-release), each with the launcher's files by name only (no address: a screenshot run downloads
// nothing, but shows the launcher's own update as offered).
class ShotReleases final : public core::update::IReleaseSource {
  public:
    std::optional<core::update::Release> Latest() override {
        const auto all = All();
        for (const core::update::Release &r : all ? *all : std::vector<core::update::Release>{})
            if (!r.prerelease) return r;
        return std::nullopt;
    }
    std::optional<std::vector<core::update::Release>> All() override {
        const char *versions = SDL_getenv("INFINITY_SHOT_RELEASE");
        if (!versions || !*versions) return std::nullopt;
        std::vector<core::update::Release> out;
        const std::string list = versions;
        for (size_t at = 0; at <= list.size();) {
            const size_t end = std::min(list.find(',', at), list.size());
            core::update::Release r;
            r.version = list.substr(at, end - at), r.tag = "v" + r.version, r.prerelease = core::update::StageOf(r.tag) != core::update::Stage::Final;
            for (const char *name : {"infinity-launcher-windows-x64.zip", "infinity-launcher-linux-x86_64.zip", "infinity-launcher-x86_64.AppImage.zip",
                                     "infinity-launcher-windows-x64.exe", "infinity-launcher-linux-x86_64", "infinity-launcher-x86_64.AppImage"})
                r.assets.push_back({name, "", 0, std::string(64, '0')});
            if (!r.version.empty()) out.push_back(std::move(r));
            at = end + 1;
        }
        return out;
    }
};

// The launcher's key for SteamGridDB: the build's, or the environment's (a developer's own).
std::string SteamGridDbKey() {
    const char *own = SDL_getenv("INFINITY_STEAMGRIDDB_KEY");
    return own && *own ? own : INFINITY_STEAMGRIDDB_KEY;
}

// A screenshot run's SteamGridDB: nothing, or INFINITY_SHOT_ART's folder: games.json for a search, grids.json, heroes.json and
// logos.json for a game's pictures.
core::games::SteamGridDb::Fetch ShotArt() {
    const fs::path folder = core::platform::EnvPath("INFINITY_SHOT_ART");
    return [folder](const std::string &url) {
        core::games::SteamGridDb::Answer answer;
        if (folder.empty()) return answer;
        for (const auto &[part, file] : {std::pair{"/search/", "games.json"}, {"/grids/", "grids.json"}, {"/heroes/", "heroes.json"}, {"/logos/", "logos.json"}})
            if (url.find(part) != std::string::npos)
                if (std::ifstream in(folder / file, std::ios::binary); in) answer.status = 200, answer.body.assign(std::istreambuf_iterator<char>(in), {});
        return answer;
    };
}

// INFINITY_SHOT_PRESS, for a picture of what comes after a page's buttons: "down down accept wait accept", one every 20 frames.
uint32_t ShotPress(int frame) {
    static constexpr std::pair<std::string_view, kit::Pad> kNames[] = {{"up", kit::Pad::Up}, {"down", kit::Pad::Down}, {"left", kit::Pad::Left},
        {"right", kit::Pad::Right}, {"accept", kit::Pad::Accept}, {"back", kit::Pad::Back}, {"lb", kit::Pad::LB}, {"rb", kit::Pad::RB}, {"y", kit::Pad::Y}, {"select", kit::Pad::Select}};
    const char *script = SDL_getenv("INFINITY_SHOT_PRESS");
    if (!script || frame < 40 || frame % 20) return 0;
    std::istringstream words(script);
    std::string word;
    for (int i = 0; i <= frame / 20 - 2; ++i)
        if (!(words >> word)) return 0;
    for (const auto &[name, pad] : kNames)
        if (word == name) return kit::Bit(pad);
    return 0;
}

// INFINITY_SHOT_PICK, for a picture of what comes after a file or folder is picked: "C:\game|C:\disc.iso", one each time one is
// asked for.
std::optional<std::string> ShotPick() {
    static int taken = 0;
    const char *list = SDL_getenv("INFINITY_SHOT_PICK");
    std::istringstream paths(list ? list : "");
    std::string path;
    for (int i = 0; i <= taken; ++i)
        if (!std::getline(paths, path, '|')) return std::nullopt;
    ++taken;
    return path;
}

// INFINITY_SHOT_POINTER, for a picture with the mouse somewhere: "960,400", in pixels of it.
void ShotPointer(int frame, kit::Input &in) {
    float x = 0, y = 0;
    const char *at = SDL_getenv("INFINITY_SHOT_POINTER");
    if (!at || std::sscanf(at, "%f,%f", &x, &y) != 2) return;
    in.pointer_valid = true;
    in.pointer_x = frame < 40 ? 0 : x, in.pointer_y = frame < 40 ? 0 : y; // it has to move there
}

} // namespace

Application::Application(Options options, const core::games::PackSet &packs, core::platform::OneLauncher *one)
    : options_(std::move(options)), packs_(packs), one_(one) {
    // the language: the player's choice (settings.json beside the library), else the computer's
    data_dir_ = core::platform::LauncherDataDir(); // main chose it (--data-folder, infinity.ini, INFINITY_DATA_DIR)
    settings_ = std::make_unique<core::settings::JsonSettingsFile>(data_dir_ / "settings.json");
    played_ = std::make_unique<core::games::PlayedGames>(*settings_);
    // the apps as they were last listed, from the start; a screenshot run asks for no newer list, and may bring a key of its own
    const bool shot = !options_.screenshot.empty(), quiet = shot && !SDL_getenv("INFINITY_SHOT_ONLINE");
    const char *shot_key = shot ? SDL_getenv("INFINITY_SHOT_SEAL_KEY") : nullptr;
    approved_mods_ = core::games::MakeApprovedMods(data_dir_, INFINITY_VERSION, !quiet, core::games::Seals(shot_key));
    approved_mods_->UseLibrary(&packs_);
    live_ = PutTogether();
    words_ = TheirWords();
    localization_ = std::make_unique<Localization>(*settings_, words_->Files());
    localization_->on_change = [this] { LanguageChanged(); };
    first_run_ = std::make_unique<FirstRun>(*settings_);
    // INFINITY_IDENTITY points the launcher at another Identity Provider (a test server)
    endpoints_ = std::make_unique<core::online::SettingsEndpoints>(*settings_);
    identity_ = std::make_shared<core::identity::NplnIdentityApi>(endpoints_->Identity());
    log::Info("identity: {}{}", endpoints_->Identity(), core::online::IsOfficialIdentity(endpoints_->Identity()) ? "" : " (a community one)");
    // INFINITY_ACCOUNTS_DIR keeps the account store elsewhere (tests, screenshots): never the player's own sign-in
    accounts_ = std::make_unique<core::identity::LauncherAccounts>(core::platform::AccountsDir());
    signin_ = std::make_unique<core::identity::SignInService>(*identity_, accounts_->store, "Infinity Launcher");
    friends_ = std::make_unique<core::identity::FriendsService>(identity_, accounts_->store, *signin_, &accounts_->store);

    servers_ = std::make_unique<core::online::BeholderDirectory>(*endpoints_);
    server_choice_ = std::make_unique<core::online::SettingsServerChoice>(*settings_);
    online_choice_ = std::make_unique<core::online::PlayerOnlineChoice>(*server_choice_, *servers_, *endpoints_);
    preparation_ = std::make_unique<core::games::ModSettingsPreparation>(*online_choice_, accounts_->shared);
    portal_ = std::make_unique<core::online::PortalApi>(*friends_, core::games::ApproverIdentity()); // the site, at the same address
    portal_community_ = std::make_unique<core::online::PortalCommunity>(*portal_);
    // profiles from the Identity Provider in use, behind the player's sign-in (the social part of the network)
    social_profiles_ = std::make_unique<core::online::IdentityProfileSource>(*friends_);
    reports_ = std::make_unique<core::online::PortalReports>(*portal_);
    seat_api_ = std::make_unique<core::online::NplnSeatApi>();
    seats_ = std::make_unique<core::online::SeatTaker>(*seat_api_, *friends_);
    adapters_ = std::make_unique<core::games::LaunchAdapters>();
    auto player = [this] { return friends_->Snapshot().phase != core::identity::FriendsSnapshot::Phase::Off ? signin_->Snapshot().name : std::string(); };
    adapters_->Add("mk8-online", std::make_unique<core::games::Mk8OnlineStart>(*online_choice_, *seats_, player,
                                                                                [this] { return localization_->Current(); }));
    adapters_->Add("opensmash", std::make_unique<core::games::OpenSmashStart>(*online_choice_, *friends_, player));
    other_servers_ = core::games::OtherServersPlay::Of(data_dir_);
    BuildGames();
    // a screenshot run asks GameBanana nothing either (unless INFINITY_SHOT_ONLINE)
    if (options_.screenshot.empty() || SDL_getenv("INFINITY_SHOT_ONLINE")) mod_source_ = std::make_unique<core::mods::GameBananaSource>();
    else mod_source_ = std::make_unique<core::mods::GameBananaSource>([](const std::string &) { return std::optional<std::string>(); });
    art_source_ = std::make_unique<core::games::SteamGridDb>(SteamGridDbKey(), quiet ? ShotArt() : core::games::SteamGridDb::Fetch());
    RegisterPages();
    // --page game:<id>: that game's page first
    if (options_.page.starts_with("game:")) {
        selection_.game_id = options_.page.substr(5);
        selection_.room = options_.room; // --room: and straight into it
        options_.page = std::string(ui::GamePage::kId);
    }
}

std::unique_ptr<core::games::LiveLibrary> Application::PutTogether() {
    merged_ = approved_mods_->Snapshot().apps;
    core::games::JsonLibraryStore store(data_dir_ / "library.json");
    const std::vector<core::games::LibraryEntry> entries = store.Load();
    auto live = std::make_unique<core::games::LiveLibrary>(
        core::games::MergeLive(packs_, merged_ ? *merged_ : std::vector<core::games::DescribedApp>(), core::games::PlayedWith(store.Apps(), entries),
                               core::games::AppsFromBefore(), entries));
    std::vector<core::games::OwnGames::Placed> own; // the player's own, among the network's
    for (const auto &e : entries)
        if (!e.gone && !e.hidden && e.aside.empty()) own.push_back({e.game_id, e.install});
    core::games::OwnGames(data_dir_ / "own").AddTo(live->packs, own);
    missing_ = static_cast<size_t>(std::count_if(entries.begin(), entries.end(), [&](const auto &e) { return !e.gone && !e.hidden && e.aside.empty() && !live->packs.Find(e.game_id); }));
    return live;
}

std::unique_ptr<core::games::GameWords> Application::TheirWords() {
    worded_ = approved_mods_->Snapshot().texts;
    return std::make_unique<core::games::GameWords>(*live_, worded_ ? *worded_ : core::games::AppTextsByApp());
}

// The games' words in other languages come after the games: put in place under the page that is there.
void Application::TakeWords() {
    if (approved_mods_->Snapshot().texts == worded_) return;
    auto words = TheirWords();
    localization_->UseGameTexts(words->Files());
    words_.swap(words);
    LanguageChanged();
}

core::games::LibraryState Application::State() const {
    using Phase = core::update::AskPhase;
    if (!live_->packs.Games().empty()) return core::games::LibraryState::Here;
    const core::games::ApprovedSnapshot now = approved_mods_->Snapshot();
    if (now.phase == Phase::Checking || now.phase == Phase::Idle || Others()) return core::games::LibraryState::Asking;
    return now.phase == Phase::Failed || !now.whole ? core::games::LibraryState::NoAnswer : core::games::LibraryState::Empty;
}

bool Application::Others() const {
    const auto now = approved_mods_->Snapshot().apps;
    const auto none = [](const auto &apps) { return !apps || apps->empty(); };
    return now != merged_ && !(none(now) && none(merged_));
}

// What the games make: their services, the ones the player has not heard of, each game's community (its own rooms' or the
// portal's), the profiles' game numbers. Built at the start and again when others are put in place (ReloadGames).
void Application::BuildGames() {
    composition_ = std::make_unique<GameComposition>(live_->packs, live_->options);
    games_ = &composition_->Games();
    composition_->UseApproved(*approved_mods_);
    std::vector<std::string> offered, quiet;
    for (const auto &g : games_->Catalog().All()) {
        if (g.infinity.own || !games_->BuiltHere(g.Id())) continue; // it is new once it can be installed here
        offered.push_back(g.Id());
        for (const auto &m : games_->ModsOf(g.Id()))
            if (m.in_use && !m.trusted) quiet.push_back(g.Id()); // a page of its own is for the developers Infinity knows
    }
    new_games_ = std::make_unique<core::games::NewGames>(*settings_, std::move(offered), static_cast<int64_t>(std::time(nullptr)), quiet);
    std::map<std::string, const core::games::InfinityProfile *> online; // by network id
    for (const auto &g : games_->Catalog().All())
        if (!g.infinity.server_game.empty()) online.emplace(g.infinity.server_game, &g.infinity);
    core::online::RoomCommunity::Sources rooms{[this] { return endpoints_->Beholder(); }, [this] { return signin_->Snapshot().name; }, [this, online](const std::string &game) {
        const auto it = online.find(game);
        return it == online.end() ? std::string() : core::online::RoomRecords(*it->second, *servers_).value_or("");
    }};
    // a server that is away, or slow on purpose, must not hold a page up: so many seconds for a whole answer
    const auto ask = [](const std::string &url) { return core::online::HttpAnswer(url, 8); };
    room_community_ = std::make_unique<core::online::RoomCommunity>(std::move(rooms), ask);
    community_ = std::make_unique<core::online::CommunityByGame>(*portal_community_);
    for (const auto &[game, profile] : online)
        if (profile->rooms) community_->Use(game, *room_community_);
    core::online::GameRecords::Sources records;
    records.address = [this, online](const std::string &game) {
        const auto it = online.find(game);
        return it == online.end() ? std::string() : core::online::RecordsAddress(*it->second, *online_choice_, *servers_);
    };
    records.careers = [this, online] {
        std::vector<std::pair<std::string, std::string>> out;
        for (const auto &[game, profile] : online) out.emplace_back(game, core::online::CareerAddress(*profile, *server_choice_, *servers_));
        return out;
    };
    // a stranger's server shows its boards, and is not told who looks
    records.player = [this, online](const std::string &game) {
        const auto it = online.find(game);
        const bool known = it != online.end() && core::online::RecordsAddress(*it->second, *online_choice_, *servers_) == core::online::CareerAddress(*it->second, *server_choice_, *servers_);
        return known ? signin_->Snapshot().name : std::string();
    };
    records_ = std::make_unique<core::online::GameRecords>(std::move(records), ask, *community_);
    std::vector<std::string> track_games; // (the profiles' game numbers from the portal's leaderboards)
    for (const auto &g : games_->Catalog().All())
        if (g.infinity.track_records || g.infinity.mastery) track_games.push_back(g.infinity.server_game);
    profile_source_ = std::make_unique<core::online::ProfileWithNumbers>(*social_profiles_, *portal_, std::move(track_games), records_.get());
    profiles_ = std::make_unique<core::online::ProfileCache>(*profile_source_);
    composition_->UsePreparation(*preparation_);
    composition_->UseNetwork([this] { return core::online::SdkEnvironment(*endpoints_); });
    composition_->UseChoices([this] { return core::online::DiscordStatus(*settings_).Environment(); });
    composition_->UseAdapters(*adapters_);
    composition_->UseOtherServers(*other_servers_);
    for (const auto &g : games_->Catalog().All()) // each game's servers asked for now, ready when it starts
        if (!g.infinity.server_game.empty()) servers_->Servers(g.infinity.server_game);
}

bool Application::CanReload() const {
    using Play = core::games::PlaySnapshot::Phase;
    const auto play = games_->Playing().phase;
    return games_->Setup().phase != core::games::SetupSnapshot::Phase::Running && play != Play::Preparing && play != Play::Running && !composition_->Mods().Job().Busy() &&
           games_->Task().phase != core::games::TaskSnapshot::Phase::Running;
}

// Other apps listed (a game came, a recomp moved on), or another online mod chosen for a game: the games put together again while
// the launcher runs, the window as it is. Every page closes first (they hold what goes), then what the games made goes, and comes
// again from the new ones. Home opens anew, and announces what is new.
void Application::ReloadGames() {
    if (!CanReload()) reload_page_.clear(); // something began just now: later, and not over whatever page there is then
    if (reload_page_.empty() && stack_.TopId() != ui::HomePage::kId) return; // when the player is back on Home
    if (!CanReload()) return;
    reload_ = false;
    stack_.Clear();
    profiles_.reset();
    profile_source_.reset();
    records_.reset();
    community_.reset();
    room_community_.reset();
    new_games_.reset();
    games_ = nullptr;
    composition_.reset();
    auto live = PutTogether();
    live_.swap(live); // the one before goes at the end, once nothing reads it
    auto words = TheirWords();
    log::Info("game library: {} game(s) put in place, of {} app(s)", live_->packs.Games().size(), merged_ ? merged_->size() : 0);
    localization_->UseGameTexts(words->Files());
    words_.swap(words);
    if (art_) art_->Use(live_->packs, live_->steamgriddb);
    BuildGames();
    LanguageChanged(); // the new games' names in the fonts
    stack_.Reset(ui::HomePage::kId);
    if (!reload_page_.empty()) stack_.Push(std::exchange(reload_page_, {}));
    stack_.Commit(&ui_, SDL_GetTicks());
}

void Application::RegisterPages() {
    pages_.Register(std::string(ui::PrivacyPage::kId), [this] { return std::make_unique<ui::PrivacyPage>(stack_, *friends_, Text()); });
    pages_.Register(std::string(ui::SignInPage::kId), [this] {
        return std::make_unique<ui::SignInPage>(*signin_, stack_, *this, *art_, *endpoints_,
                                                ui::WelcomeChoices{*localization_, *appearance_, *size_, *first_run_}, Text());
    });
    pages_.Register(std::string(ui::HomePage::kId),
                    [this] { return std::make_unique<ui::HomePage>(stack_, *this, *signin_, *games_, *art_, ui::ShellServices{*art_, *pictures_, *device_, *online_, *endpoints_, *updates_, *this, *new_games_, *played_, localization_->GameTexts(), *friends_}, selection_, *friends_, *home_layout_, Text()); });
    pages_.Register(std::string(ui::AddGamePage::kId),
                    [this] { return std::make_unique<ui::AddGamePage>(stack_, *this, *games_, composition_->ComingSoon(), *new_games_, *art_, localization_->GameTexts(), selection_, Text()); });
    pages_.Register(std::string(ui::GamePage::kId),
                    [this] { return std::make_unique<ui::GamePage>(stack_, *this, *games_, *art_, selection_, *servers_, *server_choice_, *records_, *recomp_releases_, *pictures_,
                                                composition_->Mods(), *mod_source_, *friends_, *drive_, *app_files_, *endpoints_, localization_->GameTexts(), Text());
    });
    pages_.Register(std::string(ui::GameSettingsPage::kId),
                    [this] { return std::make_unique<ui::GameSettingsPage>(*games_, selection_, Text(), localization_->GameTexts(), *input_); });
    pages_.Register(std::string(ui::OnlineOptionsPage::kId), [this] {
        return std::make_unique<ui::OnlineOptionsPage>(*games_, selection_, Text(), *media_devices_, *microphone_test_, *camera_preview_);
    });
    pages_.Register(std::string(ui::GameFoldersPage::kId),
                    [this] { return std::make_unique<ui::GameFoldersPage>(*this, *games_, selection_, Text()); });
    pages_.Register(std::string(ui::OwnGamePage::kId),
                    [this] { return std::make_unique<ui::OwnGamePage>(*this, *games_, *art_, *art_source_, *pictures_, *art_downloads_, selection_, Text()); });
    pages_.Register(std::string(ui::LauncherSettingsPage::kId),
                    [this] { return std::make_unique<ui::LauncherSettingsPage>(*localization_, *size_, *appearance_, *endpoints_, *updates_, *this, *this, *games_, *background_, core::online::AlertSettings(*settings_), core::online::DiscordStatus(*settings_), Text()); });
    pages_.Register(std::string(ui::ProfilePage::kId),
                    [this] { return std::make_unique<ui::ProfilePage>(stack_, *profiles_, *reports_, *friends_, *signin_, *games_, *art_, *art_, *pictures_, selection_, Text()); });
    pages_.Register(std::string(ui::PlayerGamePage::kId),
                    [this] { return std::make_unique<ui::PlayerGamePage>(stack_, *profiles_, *games_, *art_, *pictures_, selection_, Text()); });
    pages_.Register(std::string(ui::GalleryPage::kId), [] { return std::make_unique<ui::GalleryPage>(); });
    pages_.Register(std::string(ui::ChangelogPage::kId),
                    [this] { return std::make_unique<ui::ChangelogPage>(*updates_, *this, EmbeddedChangelog(), Text()); });
}

std::string_view Application::FirstPage() const {
    if (!options_.page.empty()) return options_.page;
    // Sign in with Discord comes first: the Infinity network needs it to play online
    return signin_->Snapshot().phase == core::identity::SignInSnapshot::Phase::SignedIn ? ui::HomePage::kId : ui::SignInPage::kId;
}

// The words drawn outside the pages (the kit's, the explorer's) and the script fonts follow the language.
// The palette for the player's light or dark, at the launcher's size.
void Application::ApplyTheme() {
    const float scale = size_ ? size_->Scale() : 1.0f;
    ui_.theme = kit::Theme(appearance_ && !appearance_->Dark() ? kit::Scheme::Light : kit::Scheme::Dark, kit::Contrast::Normal);
    ui_.theme.m.ui_scale = scale;
}

void Application::LanguageChanged() {
    const auto &text = Text();
    explorer_text_ = ui::MakeExplorerText(text);
    ui_.strings.ok = std::string(text.Get("hint.select"));
    ui_.strings.back = std::string(text.Get("hint.back"));
    ui_.strings.cancel = std::string(text.Get("common.cancel"));
    ui_.strings.space = std::string(text.Get("kit.space"));
    ui_.strings.backspace = std::string(text.Get("kit.backspace"));
    ui_.strings.cursor = std::string(text.Get("kit.cursor"));
    host_.SetFontFallbacks(localization_->Fonts());
    if (background_) background_->Words(text, title_);
}

void Application::ToggleFullscreen() { host_.SetFullscreen(!host_.IsFullscreen()); }

bool Application::IsFullscreen() const { return host_.IsFullscreen(); }

bool Application::FullscreenOnly() const { return host_.FullscreenOnly(); }

bool Application::OpenUrl(const std::string &url) {
    if (!options_.screenshot.empty()) return true; // a screenshot run opens nothing
    return ui::OpenInDesktop(url);
}

void Application::OpenFolder(const std::string &folder) {
    if (!options_.screenshot.empty()) return;
    if (files_->CanOpenExternally()) {
        ui::OpenInDesktop(ui::FolderUrl(folder));
        return;
    }
    // Steam's Game Mode: no file manager to show it in, the explorer shows it (nothing above it, no places)
    ui::ExplorerRequest req;
    req.mode = ui::ExplorerMode::Browse;
    req.purpose = "folder";
    req.root = folder;
    req.title = core::platform::ToUtf8(core::platform::FromUtf8(folder).filename());
    ui::ExplorerOpen(explorer_, req);
    explorer_owner_ = "folder";
}

void Application::PickFolder(const std::string &id, const std::string &title) {
    if (!options_.screenshot.empty())
        if (const auto given = ShotPick()) {
            picked_[id] = *given;
            return;
        }
    ui::ExplorerRequest req;
    req.mode = ui::ExplorerMode::PickFolder;
    req.purpose = id;
    req.title = title;
    req.caption = title;
    ui::ExplorerOpen(explorer_, req);
    explorer_owner_ = id;
    picked_[id] = std::nullopt;
}

void Application::PickFile(const std::string &id, const std::string &title, const std::string &extensions, const std::string &beside) {
    if (!options_.screenshot.empty())
        if (const auto given = ShotPick()) {
            picked_[id] = *given;
            return;
        }
    ui::ExplorerRequest req;
    req.mode = ui::ExplorerMode::PickFile;
    req.purpose = id;
    req.title = title; // under the list, the explorer names the file asked for
    req.icon = "file";
    req.start = beside;
    for (size_t at = 0; at <= extensions.size();) {
        const size_t end = std::min(extensions.find(';', at), extensions.size());
        if (end > at) req.exts.push_back(extensions.substr(at, end - at));
        at = end + 1;
    }
    ui::ExplorerOpen(explorer_, req);
    explorer_owner_ = id;
    picked_[id] = std::nullopt;
}

// The explorer over the page: it takes this frame's buttons (the page drew without them), its hints cover the page's,
// and its answer waits for TakePicked.
void Application::Explore() {
    const float bottom = ui_.H() - ui_.theme.m.hint_bar;
    const ui::ExplorerOut out = ui::explorer_view(ui_, explorer_, *files_, explorer_text_, bottom);
    ui_.RectFill(0, bottom, ui_.W(), ui_.H(), ui_.theme.pal.background);
    ui_.HintBar(out.hints);
    if (out.closed) picked_[explorer_owner_] = out.picked ? out.path : std::string();
}
std::optional<std::string> Application::TakePicked(const std::string &id) {
    const auto it = picked_.find(id);
    if (it == picked_.end() || !it->second) return std::nullopt;
    std::optional<std::string> answer = std::move(it->second);
    picked_.erase(it);
    return answer;
}

// What the explorer copied from a share only the launcher reads is under cache/shares.
bool Application::IsShareCopy(const std::string &path) const {
    return !path.empty() && ui::PathUnder(path, core::platform::ToUtf8(data_dir_ / "cache" / "shares"));
}

namespace {

// What the player does, however small: the next frames come at once. A stick at rest trembles, and a controller tells of its
// sensors all the time.
bool OfThePlayer(const SDL_Event &e) {
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: return e.gaxis.value > 8000 || e.gaxis.value < -8000;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_RESIZED: return true;
    default: return (e.type >= SDL_EVENT_KEY_DOWN && e.type <= SDL_EVENT_MOUSE_WHEEL) || (e.type >= SDL_EVENT_FINGER_DOWN && e.type <= SDL_EVENT_FINGER_CANCELED);
    }
}

// What a frame need not come sooner for.
bool Tells(const SDL_Event &e) {
    const bool controller = e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type <= SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED;
    return !controller || OfThePlayer(e) || e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED;
}

} // namespace

// Until the next frame is due (FramePace.h), or something comes. What a stick held aside does goes on: it is the player's.
void Application::Rest(uint64_t frame_began, const kit::Input &in) {
    const uint64_t now = SDL_GetTicks();
    if (in.held || in.pointer_down || in.stick_x != 0 || in.stick_y != 0 || in.scroll_y != 0) touched_ms_ = now;
    FramePace pace;
    pace.minimised = (SDL_GetWindowFlags(host_.Window()) & SDL_WINDOW_MINIMIZED) != 0;
    pace.active = host_.InFront();
    pace.moving = ui_.Moving();
    pace.quiet_ms = now - std::min(now, touched_ms_);
    const uint64_t due = frame_began + static_cast<uint64_t>(FrameEvery(pace));
    woken_ = false;
    for (uint64_t at = SDL_GetTicks(); at < due && !woken_ && !quit_; at = SDL_GetTicks())
        if (SDL_WaitEventTimeout(nullptr, static_cast<Sint32>(due - at))) HandleEvents();
}

void Application::HandleEvents() {
    const bool shooting = !options_.screenshot.empty();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) quit_ = true; // the system ends the session, or a signal
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) CloseWindow();
        if (e.type == SDL_EVENT_SYSTEM_THEME_CHANGED && appearance_ && appearance_->SystemChanged()) ApplyTheme();
        if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) input_->RefreshPads();
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) ToggleFullscreen();
        if (OfThePlayer(e)) touched_ms_ = SDL_GetTicks();
        woken_ |= Tells(e);
        if (shooting) continue; // a screenshot run ignores the player's input
        host_.ToRenderCoordinates(&e);
        input_->Event(e);
    }
}

void Application::CloseWindow() {
    if (!background_ || !background_->ClosesToTray()) {
        quit_ = true;
        return;
    }
    // an update that waits for the launcher to end: installed now, and the launcher is in the tray again after it
    const core::update::UpdateSnapshot update = updates_->Snapshot();
    if (update.phase == core::update::UpdateSnapshot::Phase::Ready && core::update::CompareVersions(update.version, updates_->Current()) > 0 && CanReload()) {
        quit_ = restart_ = restart_in_tray_ = true;
        return;
    }
    host_.Hide();
    background_->Tell(Text());
    log::Info("window: closed, the launcher goes on in the system tray");
}

void Application::LookBeyond() {
    played_->Watch(games_->Playing(), static_cast<int64_t>(std::time(nullptr)));
    bool open = one_ && one_->Called();
    if (ui::ISystemTray *tray = background_->Tray()) {
        const auto asked = tray->Take();
        if (asked == ui::ISystemTray::Asked::Quit) quit_ = true;
        const std::string pressed = tray->TakePressed();
        if (asked == ui::ISystemTray::Asked::Open || !pressed.empty()) open = true;
        if (const auto game = LobbyNotices::GameOf(pressed)) OpenLobbies(*game);
        if (const auto invitation = FriendNotices::InvitationOf(pressed)) OpenInvitation(*invitation);
        // started with the system, on a desktop that turns out to have no tray: the window is all there is
        if (host_.IsAway() && !tray->Here() && SDL_GetTicks() > 30000) open = true;
    }
    if (open) host_.Return();
    friends_->Quiet(host_.IsAway());
    if (notices_)
        if (const auto game = notices_->Look(*games_, background_->Tray(), ui_, host_.InFront(), Text())) OpenLobbies(*game);
    if (friend_notices_)
        if (const auto invitation = friend_notices_->Look(*friends_, *games_, localization_->GameTexts(), background_->Tray(), ui_, host_.InFront() || !options_.screenshot.empty(), Text()))
            OpenInvitation(*invitation);
}

void Application::OpenLobbies(const std::string &game_id) {
    if (signin_->Snapshot().phase != core::identity::SignInSnapshot::Phase::SignedIn) return;
    if (ui_.AnyModal() || ui_.KeyboardOpen() || explorer_.open) return; // a question about another page is open: it is answered first
    const auto &mine = games_->Games();
    const bool here = std::any_of(mine.begin(), mine.end(), [&](const auto &g) { return g.entry.game_id == game_id; });
    stack_.Reset(ui::HomePage::kId);
    selection_.game_id = game_id;
    if (here) selection_.tab = "lobbies";
    stack_.Push(here ? ui::GamePage::kId : ui::AddGamePage::kId); // one they only follow is there to be added
}

void Application::OpenInvitation(const std::string &invitation) {
    if (signin_->Snapshot().phase != core::identity::SignInSnapshot::Phase::SignedIn) return;
    if (ui_.AnyModal() || ui_.KeyboardOpen() || explorer_.open) return; // as above: Friends has it still
    selection_.invitation = invitation;
    stack_.Reset(ui::HomePage::kId);
}

int Application::Run() {
    signin_->Start();
    // a screenshot run stays offline, unless INFINITY_SHOT_ONLINE asks for the real friends list
    friends_->Quiet(options_.tray && !host_.FullscreenOnly()); // from the first sign-in on
    if (options_.screenshot.empty() || SDL_getenv("INFINITY_SHOT_ONLINE")) friends_->Start();
    if (!pages_.Has(FirstPage())) {
        log::Error("no page \"{}\"", FirstPage());
        return 2;
    }
    ui::HostOptions host_options;
    host_options.width = options_.width, host_options.height = options_.height;
    host_options.fullscreen = options_.fullscreen;
    if (core::platform::Candidate()) host_options.title += std::string(" ") + INFINITY_VERSION; // two launchers side by side: which is which
    title_ = host_options.title;
    host_options.away = options_.tray && !host_.FullscreenOnly();
    host_options.hidden = !options_.screenshot.empty();
    host_options.icon = EmbeddedLauncherIcon();
    if (!host_.Open(host_options)) {
        log::Error("{}", host_.Error());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Infinity Launcher", host_.Error().c_str(), nullptr);
        return 1;
    }
    std::vector<std::string> alone{"--tray"}; // what starts with the system, over the same data
    if (!options_.data_folder.empty()) alone.insert(alone.end(), {"--data-folder", core::platform::ToUtf8(options_.data.folder)});
    background_ = std::make_unique<Background>(*settings_, host_options.hidden || host_.FullscreenOnly() ? nullptr : ui::MakeSystemTray(host_options.icon, title_),
                                               core::platform::AutoStart(core::platform::ProgramFile(), std::move(alone)));
    input_ = std::make_unique<ui::SdlInput>();
    art_ = std::make_unique<EmbeddedGameArt>(host_.Renderer(), live_->packs, live_->steamgriddb, core::games::ApproverIdentity() + "/api/v1/art",
                                             data_dir_ / "cache" / "art");
    device_ = std::make_unique<DeviceStatusPoller>();
    online_ = std::make_unique<core::online::PortalStatusPoller>([this] { return portal_->Status(); });
    if (options_.screenshot.empty()) notices_ = std::make_unique<LobbyNotices>(*settings_, [this](std::optional<int64_t> after) { return portal_->Alerts(after); });
    friend_notices_ = std::make_unique<FriendNotices>(*settings_);
    // a screenshot run asks GitHub nothing (INFINITY_SHOT_RELEASE: a made-up latest release of every repository), unless
    // INFINITY_SHOT_ONLINE
    const bool shooting = !options_.screenshot.empty() && !SDL_getenv("INFINITY_SHOT_ONLINE");
    if (shooting) releases_ = std::make_unique<ShotReleases>();
    else releases_ = std::make_unique<core::update::GitHubReleases>("InfinityMP/Launcher");
    recomp_releases_ = std::make_unique<core::update::LatestReleases>(
        shooting ? core::update::LatestReleases::SourceFor([](const std::string &) { return std::make_unique<ShotReleases>(); })
                 : core::update::LatestReleases::SourceFor(),
        shooting ? fs::path() : data_dir_ / "cache" / "releases");
    update_downloader_ = std::make_unique<core::system::HttpDownloader>();
    drive_downloader_ = std::make_unique<core::system::HttpDownloader>();
    drive_ = std::make_unique<core::drive::FileDriveFetch>(*drive_downloader_);
    files_downloader_ = std::make_unique<core::system::HttpDownloader>();
    app_files_ = std::make_unique<core::games::AppFiles>(*files_downloader_, [](const std::string &repo) { return std::make_unique<core::update::GitHubReleases>(repo); }, data_dir_ / "tools", core::games::CurrentHost(games_->System()).platform,
                                                         [shooting](const fs::path &program) { return shooting || core::platform::RunProgram(program); });
    updates_ = std::make_unique<core::update::SelfUpdater>(*releases_, *update_downloader_, INFINITY_VERSION, shooting ? fs::path() : data_dir_);
    pictures_ = std::make_unique<RemotePictures>(host_.Renderer(), data_dir_ / "cache" / "avatars", data_dir_ / "cache" / "mods");
    art_downloads_ = std::make_unique<ArtDownloads>(data_dir_ / "cache" / "mods");
    media_devices_ = std::make_unique<ui::media::SdlMediaDevices>();
    microphone_test_ = std::make_unique<ui::media::SdlMicrophoneTest>();
    camera_preview_ = std::make_unique<ui::media::SdlCameraPreview>(host_.Renderer());
    games_->ClearShareCopies();
    files_ = std::make_unique<ui::MachineFiles>(games_->System().steam_roots, data_dir_ / "shares.txt", data_dir_ / "secrets",
                                                data_dir_ / "cache" / "shares");
    explorer_text_ = ui::MakeExplorerText(Text());
    if (const char *game = SDL_getenv("INFINITY_SELECT_GAME")) selection_.game_id = game; // --page game in a screenshot
    if (const char *tab = SDL_getenv("INFINITY_GAME_TAB")) selection_.tab = tab;
    appearance_ = std::make_unique<Appearance>(*settings_);
    appearance_->on_change = [this] { ApplyTheme(); };
    // the launcher's size: the player's, else a handheld's on a handheld and a desktop's elsewhere (the screen is known now)
    size_ = std::make_unique<InterfaceSize>(*settings_);
    size_->on_change = [this] { ui_.theme.m.ui_scale = size_->Scale(); };
    home_layout_ = std::make_unique<HomeLayout>(*settings_, games_->System(), Handheld());
    ApplyTheme();
    LanguageChanged();

    ui_.SetClipboard(&clipboard_);
    stack_.Reset(FirstPage());
    stack_.Commit(&ui_, SDL_GetTicks());

    int exit_code = 0;
    for (int frame = 1; !quit_; ++frame) {
        TakeWords();
        if (reload_) ReloadGames();
        HandleEvents();
        LookBeyond();
        if (host_.IsAway()) { // nothing is drawn; what works goes on by itself
            input_->Take(false, false); // a controller's buttons are not for a window that is not there
            games_->LibraryMove();
            if (!quit_) SDL_WaitEventTimeout(nullptr, 100);
            continue;
        }
        // a field edited in place gets the system's text input (its layout, its IME) while it is open
        if (const bool in_place = ui_.KeyboardInPlace(); in_place != text_input_) {
            text_input_ = in_place;
            if (in_place) SDL_StartTextInput(host_.Window());
            else SDL_StopTextInput(host_.Window());
        }
        kit::Input in = input_->Take(ui_.KeyboardOpen(), text_input_);
        if (!options_.screenshot.empty()) in.pressed |= ShotPress(frame), ShotPointer(frame, in);
        games_->LibraryMove(); // a library being moved: the list follows each game to its new folder
        ui_.SetPadFamily(input_->Family(), input_->Layout());
        const uint64_t began = SDL_GetTicks();
        ui_.TurnRing(host_.InFront() || !options_.screenshot.empty());
        float pw = 0, ph = 0;
        ImDrawList *draw_list = host_.BeginFrame(ui_, in.now_ms, &pw, &ph);
        ui_.BeginFrame(draw_list, pw, ph, in);
        // while the explorer is open, the page under it draws without the buttons: they are the explorer's
        const bool exploring = explorer_.open;
        uint32_t buttons = 0;
        if (exploring) {
            for (int b = 0; b < static_cast<int>(kit::Pad::Count); ++b)
                if (ui_.Pressed(static_cast<kit::Pad>(b))) buttons |= kit::Bit(static_cast<kit::Pad>(b));
            ui_.PutUnhandled(0);
        }
        stack_.Frame(ui_);
        if (exploring) {
            ui_.PutUnhandled(buttons);
            Explore();
        }
        ui_.EndFrame();
        host_.EndFrame(ui_);
        if (!options_.screenshot.empty() && frame >= options_.screenshot_frame) {
            exit_code = host_.SaveScreenshot(options_.screenshot) ? 0 : 1;
            if (exit_code == 0) log::Info("screenshot: {}", options_.screenshot.string());
            quit_ = true;
        }
        host_.Present();
        stack_.Commit(&ui_, SDL_GetTicks());
        if (options_.screenshot.empty()) Rest(began, in);
    }
    // an older version goes in: one from before the tray does not know what the system would start it with
    if (const auto update = updates_->Snapshot(); update.phase == core::update::UpdateSnapshot::Phase::Ready && core::update::CompareVersions(update.version, updates_->Current()) < 0 && background_->StartsWithSystem())
        background_->StartWithSystem(false);
    notices_.reset();
    friend_notices_.reset();
    stack_.Clear();       // the settings page has it
    background_.reset();  // the icon goes now: what is left may wait for a game to end
    return exit_code;
}

} // namespace infinity::app
