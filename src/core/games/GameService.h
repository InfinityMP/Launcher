#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/games/ApprovedMods.h"
#include "core/games/GameLibrary.h"
#include "core/games/LibraryMove.h"
#include "core/games/LiveLibrary.h"
#include "core/games/OwnGames.h"
#include "core/games/PlayPreparation.h"
#include "core/games/PlayPlaces.h"
#include "core/games/PlaySession.h"
#include "core/games/SetupJob.h"
#include "core/games/SetupPlanner.h"
#include "core/games/TaskJob.h"
#include "core/games/Uninstall.h"
#include "core/system/Runner.h"

namespace infinity::core::games {

// Who chose the release a setup installs. Launcher: an automatic update, which never replaces a choice of the player's.
// Player: theirs, updates go on after it. PlayerHeld: theirs, and it stays until they take the latest (Holds).
enum class ChosenBy { Launcher, Player, PlayerHeld };

// A community mod: an app of a developer Infinity does not vouch for, which the player agrees to before anything of it is installed.
struct CommunityApp {
    std::string app, name, developer;
};

// What Infinity's list says of a game's online mod, or of the whole recomp when that is the app.
struct ModApproval {
    update::AskPhase phase = update::AskPhase::Idle; // the list, asked for
    std::optional<ReleaseAsset> asset;               // the approved file for this game's build (none: nothing is approved)
    std::optional<TakenBack> taken_back;             // the one the player has, installed or put away, was taken back
};

// A part of the game's setup that is the player's to have or not (ManifestOption::Extra).
struct SetupExtra {
    ManifestOption option;
    bool on = false;
};

// What the game pages ask of the launcher: the player's games, what each one needs, setting them up and playing.
// Every call returns at once; long work runs on the setup and play threads and is read back by snapshot.
class IGameService {
  public:
    virtual ~IGameService() = default;

    virtual const IGameCatalog &Catalog() const = 0;
    virtual const system::SystemReport &System() const = 0;
    virtual void Refresh() = 0;
    virtual const std::vector<LibraryGame> &Games() const = 0;
    virtual const LibraryGame *Find(std::string_view game_id) const = 0;
    virtual const std::vector<FoundInstall> &Found() const = 0;
    // The games found in Recomp Launcher and added to the list since this was last asked (Home says so, once).
    virtual std::vector<std::string> TakeAdopted() = 0;

    // What the game needs before it plays online (its folder as it is now).
    virtual SetupPlan Plan(std::string_view game_id) const = 0;
    // The folder a new install of the game goes in, and the plan of one.
    virtual std::filesystem::path NewInstallDir(std::string_view game_id) const = 0;
    virtual SetupPlan PlanFresh(std::string_view game_id) const = 0;

    // Lists a game: a new install (in folder), a Recomp Launcher install, or a folder the player picked. The folder of
    // a picked one must hold the game (InspectInstall says so); false with error set otherwise.
    virtual bool AddNew(std::string_view game_id, const std::filesystem::path &folder, std::string *error) = 0;
    virtual bool AddFound(const FoundInstall &found, std::string *error) = 0;
    virtual bool AddFolder(const std::filesystem::path &folder, std::string *game_id, std::string *error) = 0;
    // A game of the player's own (OwnGames.h) added, or changed when it has an id, which it is given here else. It is there as it is
    // now once the library was put together again. false with error set: "own-name", "not-a-folder", "not-a-file" (the program), "disk".
    virtual bool KeepOwn(OwnGame &game, const OwnArt &art, std::string *error) = 0;
    virtual std::optional<OwnGame> Own(const std::string &game_id) const = 0;
    virtual bool Remove(std::string_view game_id) = 0; // off Home, its files as they are
    // The game is not listed, but the folder Infinity installs it in still holds files of it.
    virtual bool LeftBehind(std::string_view game_id) const = 0;
    // What uninstalling the game would take, and what the player may choose to take with it (Uninstall.h). Of one left
    // behind too.
    virtual UninstallPreview PreviewUninstall(std::string_view game_id) const = 0;
    // Removes what was chosen of the game's install, saves, settings and copy, and takes it off Home. false with error
    // set: "playing", "setting-up", "unknown game", or a file that could not be removed (the game stays listed then).
    virtual bool Uninstall(std::string_view game_id, const UninstallChoices &choices, std::string *error) = 0;
    // Where the player keeps the game's program, mods and data, each empty for the recomp's own place: saved and the
    // folders looked at again. false with error set: "not-a-file" (the program), "not-a-folder", or another failure.
    virtual bool SetPaths(std::string_view game_id, const RecompPaths &paths, std::string *error) = 0;

    // Starts what Plan says (copy: the player's copy when the plan needs one; in_place: read it where it is, when the
    // game can). false when a setup runs already, or
    // the plan is blocked.
    // others: the other files the recomp's setup asks for, by input id (the update, the keys)
    virtual bool StartSetup(std::string_view game_id, const std::filesystem::path &copy, const InputPaths &others, bool in_place,
                            std::string *error) = 0;
    // The licenses the game's setup needs the player to accept, or may have, that they have not accepted yet. StartSetup
    // refuses ("terms") while a required one is among them, and leaves out what another would add.
    virtual std::vector<ManifestOption> TermsToAccept(std::string_view game_id) const = 0;
    virtual void AcceptTerms(std::string_view game_id, std::string_view option_id) = 0; // remembered for its later builds
    // The optional parts of the game's setup on this computer, and whether the next one (an update that builds too) has them.
    virtual std::vector<SetupExtra> ExtrasOf(std::string_view game_id) const = 0;
    virtual void ChooseExtra(std::string_view game_id, std::string_view option_id, bool on) = 0; // remembered
    // For a game whose setup wants its .nup files in a certain way: what the ones given are, and what has to be done with
    // them first, which StartSetup does (others may have more of them than the setup asks for: kNupMore). nullopt when
    // there is nothing to look at: the copy is none, or not a .nup.
    virtual std::optional<NupLook> LookAtNups(std::string_view game_id, const std::filesystem::path &copy, const InputPaths &others) const = 0;
    // Whether the player's copy may be the game's NSP files, extracted by the launcher (others: NspExtractor.h's ids, with
    // no copy).
    virtual bool TakesNsp(std::string_view game_id) const = 0;
    // A file every game that names it shares ("switch.prod-keys"), as a game already set up was given it; "" none.
    virtual std::filesystem::path SharedInput(std::string_view shared) const = 0;
    // A release of the recomp to install over the game's (its update, or any other the player picked): Plan has it as
    // its package until a setup starts with it. Forget drops it.
    virtual void ChooseRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) = 0;
    virtual void ForgetRelease(std::string_view game_id) = 0; // and the chosen mod release
    // A release of the online mod for the next setup (it installs only the mod, unless more is needed).
    virtual void ChooseModRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) = 0;
    // An online mod, or a whole recomp, that is an app of the network: what is approved of it. AskApproved asks for the list
    // (again: also when it is fresh). A newly approved one is in Plan by itself; ChooseModRelease with it takes it over a copy
    // the player put there. A mod taken back is put away as the game starts, which then plays without it; a whole recomp taken
    // back does not start ("taken-back"), and one nothing is approved of is not installed ("not-approved").
    virtual ModApproval Approval(std::string_view game_id) const = 0;
    virtual void AskApproved(bool again) = 0;
    // The recomps and mods the game can be played with (LiveLibrary.h); empty: only the one the game library has.
    virtual const std::vector<ModOption> &ModsOf(std::string_view game_id) const = 0;
    // The consoles and tools of the app the game is played with; null: it has none, or they are not known.
    virtual std::shared_ptr<const AppExtras> Extras(std::string_view game_id) const = 0;
    // Whether one of them has a build for this computer's own system. A game without any is not installed anew: one the launcher
    // installed before, a Windows build that runs through Proton, goes on as it is. On Windows every game can be.
    virtual bool BuiltHere(std::string_view game_id) const = 0;
    // Another of them from now on: the game is described with it once the library is put together again
    // (IAppControl::RequestReload), and its setup then installs what is missing. A mod for the recomp that is there takes the
    // place of its mod, which is put away whole; another recomp has an install of its own, and the one there stays as it is.
    // false with error set: "playing", "setting-up", "unknown game", "community" (AskCommunity), or "disk" (a file of the mod there
    // is in use).
    virtual bool UseApp(std::string_view game_id, const std::string &app, std::string *error) = 0;
    // The community mod the player has not agreed to yet: `app`, which the game would be played with, or ("") the one the game's next
    // setup is of. Nothing: go on. UseApp and StartSetup refuse ("community") until they agree. It is asked once for each app, and
    // again when another developer has it.
    virtual std::optional<CommunityApp> AskCommunity(std::string_view game_id, const std::string &app = {}) const = 0;
    virtual bool AgreeToCommunity(const CommunityApp &asked) = 0; // false: it cannot be saved
    // No to what the setup would install: a game that is there is played as it is, until there is another version or the player asks.
    virtual void DeclineCommunity(std::string_view game_id) = 0;
    // The game ("": any) went to another recomp or mod, or back to another install as one was removed: until the library is put
    // together again it is in no list, and nothing can be done with it ("setting-up").
    virtual bool Switched(std::string_view game_id) const = 0;
    // Whether the online mod's pre-releases are offered to the player too (LibraryEntry::pre_releases), remembered.
    virtual void OfferPreReleases(std::string_view game_id, bool offered) = 0;
    // The recomp's setup again for the next setup, from the files the player gives anew (forgotten as ForgetRelease's).
    virtual void RequestRebuild(std::string_view game_id) = 0;
    // The copies made from network shares that no unfinished setup still needs go (as the launcher starts).
    virtual void ClearShareCopies() = 0;
    virtual SetupSnapshot Setup() const = 0;
    virtual std::string SetupGame() const = 0; // the game the setup is (or was last) for
    virtual void CancelSetup() = 0;

    virtual bool Play(std::string_view game_id, const LaunchContext &context, std::string *error) = 0;
    virtual PlaySnapshot Playing() const = 0;
    // The account of another service the game plays online with, as its settings say now; null: the player's Infinity one.
    virtual IGameAccount *AccountOf(std::string_view game_id) const = 0;
    // Where else than on Infinity's servers it can play, and going there (PlayPlaces.h; "": back to Infinity's).
    virtual std::vector<PlayPlace> PlacesOf(std::string_view game_id) const = 0;
    virtual void PlayAt(std::string_view game_id, const std::string &place) = 0;
    virtual void StopPlaying() = 0;
    // A program of the game's own the player runs from its page (GameTask). false with error set: "playing", "setting-up", "busy"
    // (another one runs), or why it cannot start. While it runs the game does not start, and nothing of it is changed.
    virtual bool RunTask(std::string_view game_id, std::string_view task, std::string_view choice, const std::filesystem::path &file, std::string *error) = 0;
    virtual TaskSnapshot Task() const = 0;
    virtual void StopTask() = 0;
    // The library: the folder new games go in. MoveLibrary takes every game installed in it to another (each whole,
    // one after another) and makes that the library; false with error: "busy", "playing", "setting-up", "same",
    // "inside" (one folder in the other), "exists" (a game's folder is there already), "disk-space".
    virtual std::filesystem::path LibraryFolder() const = 0;
    virtual std::vector<LibraryMoveItem> LibraryMovePlan(const std::filesystem::path &to, uint64_t *bytes) const = 0;
    virtual bool MoveLibrary(const std::filesystem::path &to, std::string *error) = 0;
    // Where it is; also records what moved (call each frame: the list follows the games to their new folders).
    virtual LibraryMoveSnapshot LibraryMove() = 0;
};

class GameService final : public IGameService {
  public:
    // data_dir: the launcher's own folder (downloads/, prefixes/).
    GameService(GameLibrary &library, system::ISystemProbe &probe, system::IDownloader &downloader,
                system::IProcessLauncher &processes, std::filesystem::path data_dir);
    ~GameService() override;

    const IGameCatalog &Catalog() const override { return library_.Catalog(); }
    const system::SystemReport &System() const override { return system_; }
    void Refresh() override;
    const std::vector<LibraryGame> &Games() const override { return library_.Games(); }
    const LibraryGame *Find(std::string_view game_id) const override { return library_.Find(game_id); }
    const std::vector<FoundInstall> &Found() const override { return library_.Found(); }
    std::vector<std::string> TakeAdopted() override { return library_.TakeAdopted(); }

    SetupPlan Plan(std::string_view game_id) const override;
    SetupPlan PlanFresh(std::string_view game_id) const override;

    bool AddNew(std::string_view game_id, const std::filesystem::path &folder, std::string *error) override;
    bool AddFound(const FoundInstall &found, std::string *error) override;
    bool AddFolder(const std::filesystem::path &folder, std::string *game_id, std::string *error) override;
    bool KeepOwn(OwnGame &game, const OwnArt &art, std::string *error) override;
    std::optional<OwnGame> Own(const std::string &game_id) const override;
    bool Remove(std::string_view game_id) override;
    bool LeftBehind(std::string_view game_id) const override;
    UninstallPreview PreviewUninstall(std::string_view game_id) const override;
    bool Uninstall(std::string_view game_id, const UninstallChoices &choices, std::string *error) override;
    bool SetPaths(std::string_view game_id, const RecompPaths &paths, std::string *error) override;

    bool StartSetup(std::string_view game_id, const std::filesystem::path &copy, const InputPaths &others, bool in_place,
                    std::string *error) override;
    std::vector<ManifestOption> TermsToAccept(std::string_view game_id) const override;
    void AcceptTerms(std::string_view game_id, std::string_view option_id) override;
    std::vector<SetupExtra> ExtrasOf(std::string_view game_id) const override;
    void ChooseExtra(std::string_view game_id, std::string_view option_id, bool on) override;
    std::optional<NupLook> LookAtNups(std::string_view game_id, const std::filesystem::path &copy, const InputPaths &others) const override;
    bool TakesNsp(std::string_view game_id) const override;
    std::filesystem::path SharedInput(std::string_view shared) const override;
    void ChooseRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) override;
    void ForgetRelease(std::string_view game_id) override;
    void ChooseModRelease(std::string_view game_id, const ReleaseAsset &asset, ChosenBy by) override;
    ModApproval Approval(std::string_view game_id) const override;
    void AskApproved(bool again) override;
    const std::vector<ModOption> &ModsOf(std::string_view game_id) const override;
    std::shared_ptr<const AppExtras> Extras(std::string_view game_id) const override;
    bool BuiltHere(std::string_view game_id) const override;
    bool UseApp(std::string_view game_id, const std::string &app, std::string *error) override;
    std::optional<CommunityApp> AskCommunity(std::string_view game_id, const std::string &app = {}) const override;
    bool AgreeToCommunity(const CommunityApp &asked) override;
    void DeclineCommunity(std::string_view game_id) override;
    bool Switched(std::string_view game_id) const override { return library_.Switched(game_id); }
    std::filesystem::path NewInstallDir(std::string_view game_id) const override;
    void OfferPreReleases(std::string_view game_id, bool offered) override;
    void RequestRebuild(std::string_view game_id) override;
    void ClearShareCopies() override;
    SetupSnapshot Setup() const override { return setup_.Snapshot(); }
    std::string SetupGame() const override { return setup_game_; }
    void CancelSetup() override { setup_.Cancel(); }

    bool Play(std::string_view game_id, const LaunchContext &context, std::string *error) override;
    PlaySnapshot Playing() const override { return play_.Snapshot(); }
    IGameAccount *AccountOf(std::string_view game_id) const override;
    std::vector<PlayPlace> PlacesOf(std::string_view game_id) const override;
    void PlayAt(std::string_view game_id, const std::string &place) override;
    void StopPlaying() override { play_.Stop(); }
    bool RunTask(std::string_view game_id, std::string_view task, std::string_view choice, const std::filesystem::path &file, std::string *error) override;
    TaskSnapshot Task() const override { return task_.Snapshot(); }
    void StopTask() override { task_.Stop(); }

    std::filesystem::path LibraryFolder() const override { return GameLibrary::LibraryRoot(); }
    std::vector<LibraryMoveItem> LibraryMovePlan(const std::filesystem::path &to, uint64_t *bytes) const override;
    bool MoveLibrary(const std::filesystem::path &to, std::string *error) override;
    LibraryMoveSnapshot LibraryMove() override;

    // What runs right before each start (the mod's settings); none by default.
    void SetPreparation(IPlayPreparation *preparation) { preparation_ = preparation; }
    // The list of the apps' versions that Infinity approved; without it none is installed.
    void SetApproved(IApprovedMods *approved) { approved_ = approved; }
    // The recomps and mods each game can be played with.
    void SetMods(ModOptions options) { options_ = std::move(options); }
    // What a game on the Infinity SDK is told of the network at each start, as its environment; nothing by default.
    void SetNetwork(std::function<std::map<std::string, std::string>()> network) { network_ = std::move(network); }
    // What every game of Infinity's is told at each start, whether its infinity.json names the SDK or not; nothing by default.
    void SetChoices(std::function<std::map<std::string, std::string>()> choices) { choices_ = std::move(choices); }
    // The recomps' additional setups for Play (launch adapters).
    void SetAdapters(const LaunchAdapters &adapters) { play_.UseAdapters(adapters); }
    // What starts a game on servers that are not Infinity's, and has the player's accounts there.
    void SetOtherServers(OtherServersPlay &servers) { other_servers_ = &servers, play_.UseOtherServers(servers); }

  private:
    std::optional<CommunityApp> NotAgreed(std::string_view game_id, const std::string &app) const; // whatever the setup would do
    // The launcher tried that file in this run, or the player said no to it and has not agreed since: it does not come by itself.
    bool LeftOut(const InstallFacts &facts, const LibraryEntry *entry, const std::string &sha256) const;
    OwnGames OwnOnes() const { return OwnGames(data_dir_ / "own"); }
    bool IsOwn(std::string_view game_id) const;
    bool UsedBuiltHere(std::string_view game_id) const; // BuiltHere, of the one the game is described with
    // The runner for a game's package (null: natively), made once per runner id.
    const system::IRunner *RunnerFor(const LibraryEntry &entry, Platform package_platform);
    std::string PrefixDir(std::string_view game_id) const;
    // What this start of the game is told: the player's choices, and the network (not a game not on the SDK). program: what runs is
    // of this platform.
    std::map<std::string, std::string> Told(const InfinityProfile &game, Platform program) const;
    ModApproval ApprovalOf(const InstallFacts &facts, const LibraryEntry *entry) const; // entry: null for one not in the library
    // A whole recomp's approved version, when it goes over the one there by itself: newer, and not over a version the player
    // chose, nor over a build of their own. null: it does not.
    const ReleaseAsset *NewerApproved(const InstallFacts &facts, const LibraryEntry &entry) const;
    // The approved file the next setup installs; asked: the player did, for one that would not come by itself. One that did
    // not come when the launcher tried is not in the way of playing: the player may ask for it again.
    std::optional<ReleaseAsset> ApprovedToInstall(const InstallFacts &facts, const LibraryEntry *entry, bool asked) const;
    // An install aside (LibraryEntry::aside) as its own app describes it; without a game when that app is not known now.
    struct AsideInstall {
        std::unique_ptr<BuiltInCatalog> catalog; // facts points into it
        InstallFacts facts;
    };
    AsideInstall InspectAside(const LibraryEntry &entry) const;
    bool Switching(std::string_view game_id, std::string *error) const; // Switched: refused, with why
    // The online mod of an install put away for another one, entry told what follows from it. false with why.
    static bool PutAwayFor(const InstallFacts &facts, LibraryEntry &entry, std::string *why);
    // Why the game cannot be changed now: "playing", "setting-up", "" nothing.
    const char *InUse(std::string_view game_id) const;
    // The game to uninstall: the one listed, or what is left of it in Infinity's folder. nullopt neither.
    std::optional<LibraryGame> ToUninstall(std::string_view game_id) const;
    // The folders no uninstall of game_id may remove: GuardedFolders and every other game's install.
    std::vector<std::filesystem::path> Guarded(std::string_view game_id) const;

    GameLibrary &library_;
    system::ISystemProbe &probe_;
    system::SystemReport system_;
    HostFacts host_;
    std::filesystem::path data_dir_;
    SetupJob setup_;
    PlaySession play_;
    TaskJob task_;
    IPlayPreparation *preparation_ = nullptr;
    OtherServersPlay *other_servers_ = nullptr;
    IApprovedMods *approved_ = nullptr;
    ModOptions options_;
    std::set<std::string> tried_; // the approved files (SHA-256) a setup of this run was started for
    std::function<std::map<std::string, std::string>()> network_, choices_;
    std::string setup_game_;
    // The approved file that setup installs: the library remembers it once it is there.
    struct DueMod {
        std::string game_id, app, sha256, version;
    };
    std::optional<DueMod> due_mod_;
    // What the setup leaves behind once it ends: the library has the package that was unpacked, and one that is through has
    // built the game for it. One that ended before it changed anything leaves the game as it was.
    struct DueSetup {
        std::string game_id, package_sha256;
        bool build = false;
        bool from_kept = false; // it builds from the files an earlier setup kept, none given
        bool marked = false;   // LibraryEntry::rebuild was set for it, and was not before
        bool recorded = false; // the library has its package already (a new install's)
        std::string package, package_version;
        bool held = false;
    };
    std::optional<DueSetup> due_setup_;
    void RememberSetup();
    struct Chosen {
        ReleaseAsset asset;
        ChosenBy by = ChosenBy::Launcher;
    };
    using ChosenReleases = std::map<std::string, Chosen, std::less<>>; // by game id
    static void Choose(ChosenReleases &releases, std::string_view game_id, const ReleaseAsset &asset, ChosenBy by);
    ChosenReleases chosen_;                                    // ChooseRelease's, until a setup starts with it
    std::optional<ReleaseAsset> installing_;                   // the chosen release the setup runs with (it points here)
    ChosenReleases chosen_mods_;                               // ChooseModRelease's, until a setup starts with it
    std::optional<ReleaseAsset> installing_mod_;               // the chosen mod release the setup runs with
    std::set<std::string, std::less<>> rebuilds_;              // RequestRebuild's, until a setup starts
    std::vector<std::unique_ptr<system::IRunner>> runners_;
    LibraryMoveJob library_move_;
    bool library_move_applied_ = true; // the finished move's folder is the library's
};

} // namespace infinity::core::games
