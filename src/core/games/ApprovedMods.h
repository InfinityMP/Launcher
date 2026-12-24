#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/InstallInspector.h"
#include "core/update/LatestReleases.h"

namespace infinity::core::games {

// The online mods of other authors that Infinity approved: each one an exact file, by its SHA-256. The list comes from the
// Identity Provider (GET /identity/v1/builds/pc, NobodyPlaysLonelyNow's docs/identity-provider.md, "Files for the PC"), but
// that server is not believed: an entry counts only under Infinity's seal, a signature by a key that is on no server. So
// whoever got into the server could take a mod away from players, or offer a new player an older version that was sealed
// once, and never give anybody a file that was not.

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

// What the seal signs: the kind of list, the app, the version and each file's hash, size and system, in one spelling.
std::string SealText(const ApprovedBuild &build);
bool Sealed(const ApprovedBuild &build, const std::string &seal, const std::vector<std::string> &keys);
// The public keys the launcher takes a seal of (Ed25519, base64url). None: no other author's mod is installed.
const std::vector<std::string> &SealKeys();

// The list's text. An entry this launcher does not know, or without a good seal, is left out. Nothing: not a list.
std::optional<ApprovedList> ParseApprovedList(std::string_view json, const std::vector<std::string> &keys);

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

// A mod taken back waits in the install, outside the mods folder, where no game loads it.
std::filesystem::path AwayFolder(const InstallFacts &facts);
bool PutModAway(const InstallFacts &facts, std::string *error);
// Back in its place before another version goes over it, which keeps the player's settings of it.
void BringModBack(const InstallFacts &facts);

struct ApprovedSnapshot {
    update::AskPhase phase = update::AskPhase::Idle;
    // The last one that came; null: none yet. Before this run's first answer: what was taken back when the launcher last knew,
    // and nothing to install.
    std::shared_ptr<const ApprovedList> list;
};

class IApprovedMods {
  public:
    virtual ~IApprovedMods() = default;
    // In the background; not again while an answer is fresh, unless the player asks (`again`).
    virtual void Ask(bool again = false) = 0;
    virtual ApprovedSnapshot Snapshot() const = 0;
    // Until the answer to Ask came, at most this long (a setup without a window).
    virtual void Wait(std::chrono::milliseconds most) const = 0;
};

class ApprovedMods final : public IApprovedMods {
  public:
    using Fetch = std::function<std::optional<std::string>()>; // the list's text; nothing: it did not come
    // `kept`: the file the last list stays in, so that a mod taken back is so without a connection too ("": none).
    explicit ApprovedMods(Fetch fetch, std::filesystem::path kept = {}, std::vector<std::string> keys = SealKeys());
    ~ApprovedMods() override;
    ApprovedMods(const ApprovedMods &) = delete;
    ApprovedMods &operator=(const ApprovedMods &) = delete;

    void Ask(bool again = false) override;
    ApprovedSnapshot Snapshot() const override;
    void Wait(std::chrono::milliseconds most) const override;

  private:
    void Work();

    Fetch fetch_;
    std::filesystem::path kept_;
    std::vector<std::string> keys_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, answered_;
    ApprovedSnapshot now_;
    std::chrono::steady_clock::time_point next_{}; // when an Ask asks again
    bool stop_ = false;
    std::thread worker_;
};

// Whose list counts: Infinity's own, whichever Identity Provider the player signs in at (INFINITY_IDENTITY: a test's).
std::string ApproverIdentity();
// GET <identity>/identity/v1/builds/pc.
std::optional<std::string> FetchApproved(const std::string &identity);

} // namespace infinity::core::games
