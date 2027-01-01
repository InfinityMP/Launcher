#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/drive/FileDrive.h"
#include "core/games/AppFiles.h"
#include "core/games/GameService.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "core/identity/Session.h"
#include "core/online/Endpoints.h"
#include "core/online/GameCommunity.h"
#include "core/online/ServerChoice.h"
#include "core/update/LatestReleases.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/ExtrasView.h"
#include "ui/pages/GameAccountView.h"
#include "ui/pages/GameCommunityView.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/LeaderboardView.h"
#include "ui/pages/ModsView.h"
#include "ui/pages/UninstallView.h"

namespace infinity::ui {

// One game, as a game client shows it: its picture across the page with its logo, a bar with the one thing to do next
// in the game's colour (Play, Set up, Update, Stop; the setup's progress beside it while it runs), what is known of it
// and its other actions; then tabs: the live lobbies, the leaderboard, its mods, the servers and its installation (what
// it takes to play, where its files are). LB / RB move between the tabs.
class GamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "game";
    enum class Tab { Lobbies, Board, Soon, Mods, Tools, Servers, Install }; // Soon: one of the game's tabs still to come
    struct TabDef {
        Tab tab;
        std::string key, icon, label;
        bool soon = false; // the "coming soon" badge
    };

    GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
             core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, core::online::IGameCommunity &community,
             core::update::ILatestReleases &releases, IRemotePictures &pictures, core::mods::IModManager &mods, core::mods::IModSource &mod_source,
             core::identity::IPrivacyConsent &consent, core::drive::IFileDriveFetch &drive, core::games::IAppFiles &files,
             const core::online::IEndpoints &endpoints, const core::i18n::IGameTexts &game_texts, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void Frame(kit::Ui &ui) override;
    bool OnBack() override;

  private:
    void Hero(kit::Ui &ui, const core::games::LibraryGame &g, const core::online::CommunitySnapshot &c, uint32_t accent, float top, float bottom);
    float ActionBar(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const core::online::CommunitySnapshot &c,
                    uint32_t accent, float x0, float y, float x1);
    // quick: an update that builds only the recomp's own part (update_minutes), not the game from the copy
    void Progress(kit::Ui &ui, const core::games::SetupSnapshot &s, float x0, float cy, float x1, uint32_t accent, bool quick = false);
    float Notes(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1);
    // install_news: the installation has an update to take, which its tab tells
    float Tabs(kit::Ui &ui, const std::vector<TabDef> &tabs, bool install_news, uint32_t accent, float x0, float y, float x1);
    void ChangeOwn(const core::games::LibraryGame &g); // the player's own game: the page it was added with
    float InstallOwn(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1);
    float Install(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const std::optional<ExtrasView::Ps5Program> &ps5,
                  uint32_t accent, float x0, float y, float x1);
    // Infinity's own recomp's latest release and its own online mod's, queued by themselves for the next setup (the main
    // button then updates).
    void AutoQueue(const core::games::LibraryGame &g);
    // The online mod's release offered (a pre-release too when the player wants them), when newer than the one installed.
    std::optional<core::update::Release> NewerMod(const core::games::LibraryGame &g) const;
    core::update::LatestSnapshot NamedRecomp(const core::games::LibraryGame &g) const;
    // The releases to choose from are the recomp's, or its online mod's.
    enum class Part { Recomp, Mod };
    std::string RepoOf(const core::games::LibraryGame &g, Part part) const;
    // Each of the two, as the page shows it: what it is and whose, and whether there is a newer one.
    struct PartInfo {
        std::string name, author, version; // the version installed, else the one to be
        bool installed = false, community = false;
    };
    PartInfo About(const core::games::LibraryGame &g, Part part) const;
    struct PartUpdate {
        std::string state;
        uint32_t colour = 0; // of the state (0: the accent)
        std::string note;    // under its card
        bool install = false, busy = false;
        std::function<void()> act; // what pressing it does, in this same frame; null: nothing
    };
    PartUpdate UpdateOf(kit::Ui &ui, const core::games::LibraryGame &g, Part part);
    float PartCard(kit::Ui &ui, const core::games::LibraryGame &g, Part part, uint32_t accent, float x0, float y, float x1);
    // The PlayStation 5 program's card, as theirs.
    float Ps5Card(kit::Ui &ui, const ExtrasView::Ps5Program &ps5, uint32_t accent, float x0, float y, float x1);
    struct PartLook {
        const char *id, *icon;
        std::string kind; // over its name
    };
    float DrawPart(kit::Ui &ui, const PartLook &look, const PartInfo &info, const PartUpdate &update, bool able, uint32_t accent, float x0, float y, float x1);
    bool Busy(const core::games::LibraryGame &g) const; // a setup runs, or the game does
    // "Other versions": every release of the part, listed once GitHub answered.
    float VersionsRow(kit::Ui &ui, const core::games::LibraryGame &g, Part part, bool busy, float x0, float y, float x1);
    void Versions(kit::Ui &ui, const core::games::LibraryGame &g, Part part, const std::vector<core::update::Release> &releases);
    // "Install a version": one typed, found without GitHub's API
    float TypedRow(kit::Ui &ui, const core::games::LibraryGame &g, Part part, bool busy, float x0, float y, float x1);
    // The player's choice of a version: an older one than the latest is held.
    core::games::ChosenBy ByPlayer(const std::string &version, const std::string &repo) const;
    std::string StageText(const core::update::Release &release) const; // "Alpha", "Beta", "Pre-release"; "" a finished one
    void Offer(kit::Ui &ui, const core::games::LibraryGame &g, const core::update::Release &release,
               const std::optional<core::games::ReleaseAsset> &asset);
    void OfferMod(kit::Ui &ui, const core::games::LibraryGame &g, const core::update::Release &release,
                  const std::optional<core::games::ReleaseAsset> &asset);
    void AskInstall(kit::Ui &ui, kit::ModalSpec modal, bool installable);
    float Extras(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1); // the setup's optional parts
    float FolderRows(kit::Ui &ui, const core::games::LibraryGame &g, float x0, float y, float x1); // those its manifest has the player open
    // The programs of the game the player can run (GameTask): each a row, then which way, the file, and what it said.
    float TaskRows(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1);
    void TaskModals(kit::Ui &ui, const core::games::LibraryGame &g);
    void RunTask(const core::games::LibraryGame &g, const std::string &file);
    // Meeting without a server (Connect): what it means and what to do next, then the host's address.
    void AskConnect(kit::Ui &ui, const core::games::LibraryGame &g, core::games::LaunchContext::Meet meet);
    bool TakeConnect(kit::Ui &ui); // the player went on: the game starts so
    // The game's own word in the player's language, else as its manifest has it.
    std::string GameWord(const core::games::LibraryGame &g, const std::string &key, const std::string &word) const;
    float Rebuild(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1);
    float Failure(kit::Ui &ui, const core::games::SetupSnapshot &s, float x0, float y, float x1);
    // the drive's answer for the setup that asked it: its files used, or on without them
    void TakeDrive(kit::Ui &ui, const core::games::LibraryGame &g);
    void DriveProgress(kit::Ui &ui, const core::drive::DriveSnapshot &s, float x0, float cy, float x1, uint32_t accent);
    void BeginSetup(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan);
    enum class After { Play, FrontEnd, Setup };
    // Asks which saves are the player's when several folders hold some; true when asked (after goes on once they said).
    bool AskSaves(kit::Ui &ui, const core::games::LibraryGame &g, After after);
    void TakeSavesAnswer(kit::Ui &ui);
    bool AskCommunity(kit::Ui &ui, const std::string &app);
    void ChangeApp(kit::Ui &ui, const std::string &app); // another of the game's recomps and mods
    void Refused(const std::string &error); // Play or Set up did not start
    void AskForCopy(kit::Ui &ui, const core::games::LibraryGame &g);
    enum class CopyKind { Nsp, File, Folder }; // NSP files the launcher extracts, or what the recomp's setup takes
    std::filesystem::path LastCopy(const core::games::LibraryGame &g) const;
    void UseLastCopy(kit::Ui &ui, const core::games::LibraryGame &g);
    void UseNsp();
    // The file given for an input the last time, or for another game that shares it, while it is still there; "" none.
    std::filesystem::path KnownInput(const core::games::LibraryGame &g, const core::games::ManifestInput &input) const;
    std::vector<core::games::ManifestInput> Inputs(const core::games::LibraryGame &g) const;
    void PickCopy(const core::games::LibraryGame &g, bool file);
    // The copy is chosen: the setup's other files are asked in turn (the update, the keys), then it starts. in_place:
    // how the copy is read when that is known already (else the player is asked).
    void CopyChosen(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy, std::optional<bool> in_place);
    void AskNextInput(kit::Ui &ui, const core::games::LibraryGame &g);
    void PickInput(const core::games::LibraryGame &g);
    bool AskAboutNups(kit::Ui &ui, const core::games::LibraryGame &g);
    void PickNup(const core::games::LibraryGame &g);
    std::string BytesDone(uint64_t done, uint64_t total, double speed) const;
    void ChooseCopyMode(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy);
    // Starts the setup, once the player has answered for each license its build needs.
    void StartSetup(kit::Ui &ui, const std::string &copy, bool in_place);
    bool AskTerms(kit::Ui &ui, const std::string &copy, bool in_place); // true when one was asked
    void Modals(kit::Ui &ui, const core::games::LibraryGame &g);
    std::string PlanText(const core::games::LibraryGame &g, const core::games::SetupPlan &plan) const;

    INavigator &navigator_;
    IAppControl &app_;
    core::games::IGameService &games_;
    IGameArt &art_;
    GameSelection &selection_;
    core::online::IGameCommunity &community_;
    core::update::ILatestReleases &releases_;
    core::identity::IPrivacyConsent &consent_;
    core::drive::IFileDriveFetch &drive_;
    const core::online::IEndpoints &endpoints_;
    std::string drive_wanted_;  // the game whose files the drive is fetching for its setup
    bool skip_drive_ = false;   // BeginSetup again after the drive: on with the player's own files
    const core::i18n::IGameTexts &game_texts_;
    const core::i18n::ITextCatalog &text_;
    std::optional<core::games::ReleaseAsset> offered_; // the release the update's question is about (none: no file for this computer)
    std::string offered_page_;                         // its page on GitHub
    std::string offered_version_;                      // its version (another than the latest: held once installed)
    std::optional<core::games::ReleaseAsset> mod_offered_; // the online mod's release its question is about
    std::string mod_offered_page_, mod_offered_version_;
    std::string versions_wanted_;                      // the game whose releases the player asked to see (shown once known)
    Part versions_part_ = Part::Recomp;                // and which of its two
    std::vector<core::update::Release> versions_;      // the releases the versions' list shows
    std::string typed_recomp_, typed_mod_;             // the versions being typed
    std::string typed_wanted_, typed_asked_;           // the game a typed version was asked for, and that version
    Part typed_part_ = Part::Recomp;
    GameCommunityView view_;
    LeaderboardView boards_; // the leaderboard tab; draws its global board with view_
    ModsView mods_;
    ExtrasView extras_; // its consoles and tools
    UninstallView uninstall_;
    GameAccountView account_;
    bool OnlyHere(const core::games::LibraryGame &g) const; // the game or its setup runs or is about to: the bar is this computer's
    Tab tab_ = Tab::Install;
    bool more_ = false; // the installation's other options are open
    std::string soon_key_;                  // which of the game's tabs still to come, when tab_ is Soon
    bool Shown(const TabDef &t) const { return t.tab == tab_ && (t.tab != Tab::Soon || t.key == soon_key_); }
    void Show(const TabDef &t) { tab_ = t.tab, soon_key_ = t.key; }
    float Soon(kit::Ui &ui, const TabDef &t, uint32_t accent, float x0, float y, float x1);
    std::optional<Tab> drawn_tab_;          // the tab drawn last (none: the game was opened or changed since)
    bool pick_tab_ = true; // a game was opened: its first tab, or its installation while it is not ready
    std::string scope_;                     // the leaderboard shown (a ranked game's mode; "" its first)
    std::string shown_game_;                // the game the tab and the board are for
    uint64_t seen_setup_ = 0, seen_play_ = 0;
    std::string setup_again_; // the game that ended asking to be set up again: its setup starts on this page's next frame
    bool swap_agreed_ = false;
    std::optional<core::games::CommunityApp> asking_community_; // the community mod being asked about
    std::string community_change_;          // the app the game goes to on yes ("": its setup goes on)
    bool community_anew_ = false;          // that setup is one from files given anew: they are asked for next
    std::vector<CopyKind> copy_kinds_;      // the choices "what is your copy" offered
    bool from_nsp_ = false;                 // the copy comes as NSP files: no copy picked, they are among the other files
    std::string picked_copy_;               // the copy picked, while the player says how to use it
    std::optional<bool> picked_in_place_;   // how it is read, when the player was not to be asked
    core::games::InputPaths other_inputs_;  // the setup's other files the player gave
    std::vector<std::string> skipped_inputs_; // the optional ones the player went without
    bool nup_agreed_ = false;               // the player said yes to their .nup files being joined or split
    std::filesystem::path nup_wrong_;       // the .nup that does not do; "" one is missing
    std::string asking_input_;              // the input being asked for
    std::filesystem::path offered_input_;   // the file offered for it; "" none
    core::games::ManifestOption asking_terms_;  // the license being asked about, and the setup that waits for the answer
    std::string terms_copy_;
    bool terms_in_place_ = false;
    std::vector<std::string> declined_terms_;   // the optional ones the player went without
    bool same_inputs_ = false;              // the last setup's files are taken as they are (an update), not offered
    std::string joining_, room_;            // the room asked for (in the lobbies, or a friend's), and the one the start under way goes to
    core::games::LaunchContext::Meet meet_ = core::games::LaunchContext::Meet::Server; // and how the start under way meets others
    std::string address_;                   // the host's, as last typed
    enum class StartWay { Play, FrontEnd, Host, Join };
    std::vector<StartWay> start_ways_;      // what the caret's question offers, in order
    std::string task_, task_choice_;        // the game's task asked about
    bool task_shown_ = false;               // it runs, and what it says is waited for
    std::optional<bool> play_after_privacy_; // Play waits for the privacy policy (true: the recomp's own front end asked for)
    // Play or Set up waits for the player to say which saves are theirs (InstallFacts::saves_places)
    After after_saves_ = After::Play;
    std::vector<std::filesystem::path> saves_asked_; // the folders offered, in order
    bool saves_chosen_ = false;                      // they said: it goes on at the next frame
    std::string error_code_, error_detail_; // why Set up or Play did not start
};

} // namespace infinity::ui
