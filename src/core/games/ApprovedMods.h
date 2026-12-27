#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/games/AppTexts.h"
#include "core/games/GameDescriptor.h"
#include "core/games/InstallInspector.h"
#include "core/update/LatestReleases.h"

namespace infinity::core::games {

class PackSet;

// The online mods on Infinity's list, and the recomps with their multiplayer built in: each one an exact file, by its SHA-256.
// The list comes from the Identity Provider (GET /identity/v1/builds/pc, its docs/identity-provider.md, "Files for the PC").
// Infinity can seal a version: a signature by a key that is on no server. While seals are needed (Seals()), whoever got into the
// server could take a mod away from players, and never give anybody a file that was not sealed. They are not needed now: versions
// are approved by themselves, and the list is believed as it comes. A seal that is there still has to be a good one.
// A file of an approved version, for one system.
struct ApprovedFile {
    std::string system; // "windows-x64"; one a later launcher knows is left as it is: the seal is about all of them
    std::string name;
    uint64_t size = 0;
    std::string sha256;
};

struct ApprovedBuild {
    std::string app;     // the app's id on the network ("starblazer")
    std::string version;
    std::string repo, tag; // the release on GitHub its files are in
    std::vector<ApprovedFile> files;
    // For show, and not under the seal: the app's name, who made it ("Ann, Bob") and its game's number on SteamGridDB (0: none).
    std::string name, authors;
    uint64_t steamgriddb = 0;
    // As the server says it, and not under the seal either.
    std::string developer; // whose app it is
    bool trusted = false;  // Infinity knows that developer ("verified"); any other's is a community mod, and the player is told so
    std::string Whose() const; // the developer, never "": for want of a name the owner of its repository
    std::string entry;     // the list's entry as it came (kept with its manifest)
    // A recomp released by somebody else: the files its infinity.json names, by their SHA-256, for want of any of its own.
    std::vector<std::string> pinned;
    const ApprovedFile *Manifest() const; // its infinity.json, one of its files; null: an older entry, without one
    bool HasFiles() const;                // for a system the launcher knows
    bool Has(std::string_view sha256) const; // that file is approved with it
};

// Taken back since: a version for good, or an app for now.
struct TakenBack {
    std::string app;
    bool paused = false;
    std::vector<std::string> sha256; // the files it is about; empty: whatever the app had
    std::string reason;              // plain text for players ("" none given)
};

struct ApprovedList {
    std::vector<ApprovedBuild> builds;
    std::vector<TakenBack> taken_back;
    const ApprovedBuild *Of(std::string_view app) const;                                // null: nothing approved
    const TakenBack *About(std::string_view app, std::string_view sha256) const;       // null: still good
};

// An app and the infinity.json of its approved version: what the live game library is made of (LiveLibrary.h).
struct DescribedApp {
    ApprovedBuild build;
    std::string manifest;
    bool listed = false; // the list has it now; one that is not stays for the player who has it
    bool operator==(const DescribedApp &o) const {
        return build.app == o.build.app && build.entry == o.build.entry && manifest == o.manifest && listed == o.listed;
    }
};

constexpr size_t kMaxManifest = 128 * 1024; // an infinity.json's most

// What the seal signs: the kind of list, the app, the version and each file's hash, size and system, in one spelling.
std::string SealText(const ApprovedBuild &build);
bool Sealed(const ApprovedBuild &build, const std::string &seal, const std::vector<std::string> &keys);
// The public keys the launcher takes a seal of (Ed25519, base64url).
const std::vector<std::string> &SealKeys();
// The seals a list is held to. needed: an entry without one is left out; else it is taken as it is.
struct SealCheck {
    std::vector<std::string> keys;
    bool needed = true;
    SealCheck() = default;
    SealCheck(std::initializer_list<std::string> k) : keys(k) {}
    SealCheck(std::vector<std::string> k, bool need) : keys(std::move(k)), needed(need) {}
};
// The launcher's own. key: another one than Infinity's (a test's list). Whether seals are needed is decided here alone.
SealCheck Seals(const char *key = nullptr);

// The list's text. An entry this launcher does not know, or whose seal is not as `seals` wants it, is left out. Nothing: not a list.
std::optional<ApprovedList> ParseApprovedList(std::string_view json, const SealCheck &seals);

// The apps whose players meet those on a Nintendo Switch: the ones with a version of their patch on Infinity's list for that console
// (GET /identity/v1/crossplay/switch), which is what the Switch app offers there.
using CrossPlayApps = std::set<std::string, std::less<>>;
std::optional<CrossPlayApps> ParseCrossPlay(std::string_view json); // nothing: not that list

// The approved file for a build of the game for `system`, as the game's own mod would be installed. Nothing: none for it.
std::optional<ReleaseAsset> ApprovedAsset(const ModSpec &mod, const ApprovedList &list, Platform system);
// Whether that file is older than one this launcher installed here: never taken, whatever the server says of the newer one.
bool OlderThanTaken(const InstallFacts &facts, const ReleaseAsset &approved);
// Whether that file is installed by itself: no mod is there, or an older one that was approved. A copy the player put there
// stays until they ask.
bool TakesApproved(const InstallFacts &facts, const ReleaseAsset &approved);

// The approved file a mod's folder was unpacked from: written into it by the launcher, whatever the archive says of itself.
inline constexpr const char *kApprovedMarker = ".infinity-approved";
struct ApprovedRecord {
    std::string sha256, version;
};
std::optional<ApprovedRecord> ReadApprovedRecord(const std::filesystem::path &mod_dir);
std::string ApprovedRecordText(const ApprovedRecord &record);

// A mod taken back waits in the install, outside the mods folder, where no game loads it. It never goes back: the next version
// takes the player's settings from it, and it stays there, in case they miss anything else of theirs.
std::filesystem::path AwayFolder(const InstallFacts &facts);
bool PutModAway(const InstallFacts &facts, std::string *error);

struct ApprovedSnapshot {
    update::AskPhase phase = update::AskPhase::Idle;
    // The last one that came; null: none yet. Before this run's first answer: what was taken back when the launcher last knew,
    // and nothing to install.
    std::shared_ptr<const ApprovedList> list;
    // The apps the list describes, in its order, and after them those it no longer has. From the start: as they were last kept.
    // The same pointer for as long as nothing of them changes. An app whose newest version this launcher cannot read stays as
    // it was described before, and nothing of it is in `list` to install.
    std::shared_ptr<const std::vector<DescribedApp>> apps = {};
    // Their words in other languages, as far as they are here: they come after the apps, and nothing waits for them. The same
    // pointer for as long as none of them changes.
    std::shared_ptr<const AppTextsByApp> texts = {};
    // Those that play with a Nintendo Switch; null: not known. From the start: as they were last kept.
    std::shared_ptr<const CrossPlayApps> crossplay = {};
    bool whole = true; // false: the infinity.json of some app on the list did not come; it is asked for again soon
};

class IApprovedMods {
  public:
    virtual ~IApprovedMods() = default;
    // In the background; not again while an answer is fresh, unless the player asks (`again`). Once asked for, the list comes
    // again by itself every few hours.
    virtual void Ask(bool again = false) = 0;
    virtual ApprovedSnapshot Snapshot() const = 0;
    // Until the answer to Ask came, at most this long (a setup without a window).
    virtual void Wait(std::chrono::milliseconds most) const = 0;
    // The game library a new version has to find its place in, else the one before stays. It must live until another is given;
    // null: none.
    virtual void UseLibrary(const PackSet *library) { (void)library; }
};

class ApprovedMods final : public IApprovedMods {
  public:
    using Fetch = std::function<std::optional<std::string>()>; // the list's text; nothing: it did not come
    // An approved version's infinity.json, by its app and SHA-256; nothing: no answer came, and an empty text: it is not there.
    using FetchManifest = std::function<std::optional<std::string>(const std::string &app, const std::string &sha256)>;
    // A file of that version's release (its words in other languages); as above.
    using FetchTexts = std::function<std::optional<std::string>(const ApprovedBuild &build, const ApprovedFile &file)>;
    // `kept`: the file the last list stays in, so that a mod taken back is so without a connection too ("": none).
    // `manifest`: without it no app is described. The manifests and the texts stay in "approved" beside `kept`.
    explicit ApprovedMods(Fetch fetch, std::filesystem::path kept = {}, SealCheck seals = Seals(), FetchManifest manifest = {},
                          std::string launcher_version = {}, FetchTexts texts = {}, Fetch crossplay = {});
    ~ApprovedMods() override;
    ApprovedMods(const ApprovedMods &) = delete;
    ApprovedMods &operator=(const ApprovedMods &) = delete;

    void Ask(bool again = false) override;
    ApprovedSnapshot Snapshot() const override;
    void Wait(std::chrono::milliseconds most) const override;
    void UseLibrary(const PackSet *library) override;

  private:
    bool Joins(const DescribedApp &now, const DescribedApp &old, const std::vector<DescribedApp> &apps, std::string *why) const;
    void Work();
    // The apps of a new list, their manifests fetched where they are new; what cannot be described leaves the list. false: one
    // did not come, and is asked for again soon.
    bool Describe(ApprovedList &list, std::vector<DescribedApp> &apps);
    void ReadKept(const ApprovedList &last);
    void Keep(const DescribedApp &app) const;
    // The words of the apps there are now, those that are new fetched. false: some did not come.
    bool TakeTexts();
    // Who plays with a Nintendo Switch. false: no answer came; what was known stays.
    bool TakeCrossPlay();
    std::filesystem::path KeptCrossPlay() const;
    std::filesystem::path KeptApp(const std::string &app) const;
    std::filesystem::path KeptTexts(const std::string &app) const;
    bool Stopping() const;
    bool Wanted() const; // it is stopping, or the list was asked for meanwhile

    Fetch fetch_;
    FetchManifest manifest_;
    FetchTexts texts_;
    Fetch crossplay_;
    std::filesystem::path kept_;
    SealCheck seals_;
    std::string version_;
    mutable std::mutex library_mutex_;
    const PackSet *library_ = nullptr;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, answered_;
    ApprovedSnapshot now_;
    std::chrono::steady_clock::time_point next_{}; // when an Ask asks again
    std::optional<std::chrono::steady_clock::time_point> due_; // when it is asked for by itself, once it was asked for
    bool stop_ = false;
    std::thread worker_;
};

// The list as the launcher runs it, kept in the data folder ("": nowhere). online: false asks nobody (a screenshot).
std::unique_ptr<ApprovedMods> MakeApprovedMods(const std::filesystem::path &data_dir, std::string launcher_version, bool online = true,
                                               SealCheck seals = Seals());

// Whose list counts: Infinity's own, whichever Identity Provider the player signs in at (INFINITY_IDENTITY: a test's).
std::string ApproverIdentity();
// GET <identity>/identity/v1/builds/pc.
std::optional<std::string> FetchApproved(const std::string &identity);
// GET <identity>/identity/v1/crossplay/switch.
std::optional<std::string> FetchCrossPlay(const std::string &identity);
// GET <identity>/identity/v1/builds/pc/<app>/<sha256>.json.
std::optional<std::string> FetchApprovedManifest(const std::string &identity, const std::string &app, const std::string &sha256);
// A small file of the version's release on GitHub.
std::optional<std::string> FetchReleaseFile(const ApprovedBuild &build, const ApprovedFile &file);

} // namespace infinity::core::games
