#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GameCommands.h"
#include "core/games/GameDescriptor.h"
#include "core/games/NupLayout.h"
#include "core/games/Placeholders.h"
#include "core/system/Download.h"
#include "core/system/Process.h"
#include "core/system/Runner.h"

namespace infinity::core::games {

// What to do to make a folder ready to play online. The wizard decides which parts (a fresh install: all; a Recomp
// Launcher install of a recomp that runs our mod: only the mod).
struct SetupRequest {
    const GameDescriptor *game = nullptr;
    std::filesystem::path install;        // {install}
    RecompPaths paths;                    // the parts the player keeps elsewhere (empty: the recomp's own places)
    std::filesystem::path copy;         // the player's copy ("" when not needed)
    NupWork nups;                       // the player's .nup files made into those the setup wants, before all else (copy and others name them already)
    std::filesystem::path keep_copy;    // the copy is the launcher's own, soon cleared: it is moved here first ("": it stays where it is)
    std::vector<std::filesystem::path> spent; // the launcher's own copies nothing reads after the setup: removed once it is done
    // what the player picked on another computer (a share, mounted or not): copied to its place in the install first, so
    // the setup reads this disk, not the network (from, to). copy and others name the places already.
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> from_share;
    InputPaths others;                    // the other files the setup asks for (the game's update, keys; the copy's NSPs)
    SetupChoices choices;                 // the setup's options that are on, the version it is for
    bool in_place = false;                // the copy is read where it is (the game's InPlaceSetup)
    const ReleaseAsset *package = nullptr; // unpack this package into install first (null: keep what is there)
    bool install_mod = true;
    const ReleaseAsset *mod = nullptr;    // the online mod's release to install (null: the pinned one)
    bool mod_taken_back = false;          // the copy of it that is there was taken back: only the new one says what stays of it
    bool build = true;                    // run the recomp's setup (prepare)
    bool check = false;                   // only to be sure the game is still set up: one that ends before its first step had nothing it could do
    int jobs = 0;                         // CPU threads for the build (0: the recomp's own choice)
    std::filesystem::path downloads;      // where downloads are kept (resumed, checked, deleted once used)
    std::filesystem::path tools;          // where the launcher's own tools are (nstool)
    Platform host = Platform::WindowsX64; // this computer, for them
    const system::IRunner *runner = nullptr; // the setup through Proton/Wine (null: natively)
    std::string prefix;                   // the runner's prefix folder
};

struct SetupSnapshot {
    enum class Phase { Idle, Running, Done, Failed, Cancelled };
    enum class Stage { None, Nup, Download, Unpack, Mod, Copy, Extract, Build }; // Nup: .nup files joined or split; Copy: to its lasting place
    Phase phase = Phase::Idle;
    Stage stage = Stage::None;
    double overall = 0;                   // 0..1, the whole job
    double stage_fraction = 0;            // 0..1, the current stage
    std::string label;                    // what the recomp says it does ("Copying RomFS")
    uint64_t received = 0, total = 0;     // bytes, of Nup's step, Download or Copy (total 0: not known)
    double bytes_per_second = 0;
    bool mod_installed = false;           // the online mod's step is done, whatever becomes of the rest
    bool package_begun = false, package_unpacked = false; // the recomp's files are being replaced; they all were
    std::string error_code;               // "download", "hash", "unpack", "build", "wrong-input", "missing"...
    std::string error;                    // the detail, for the player and the log
    std::vector<std::string> tail;        // the last lines the setup printed (for a failure)
    uint64_t revision = 0;
};

// Runs a SetupRequest on a thread of its own. Every call returns at once.
class SetupJob {
  public:
    SetupJob(system::IDownloader &downloader, system::IProcessLauncher &processes);
    ~SetupJob();
    SetupJob(const SetupJob &) = delete;
    SetupJob &operator=(const SetupJob &) = delete;

    // false when a job is running already.
    bool Start(SetupRequest request);
    SetupSnapshot Snapshot() const;
    void Cancel();
    void Stop(); // Cancel, and it has ended

  private:
    void Run(SetupRequest request);
    bool Steps(SetupRequest &request, const std::filesystem::path &extracted);
    // The copy given as NSP files (NspExtractor.h), extracted into a folder that then is the copy.
    bool ExtractCopy(SetupRequest &request, const std::filesystem::path &extracted);
    bool MakeNups(const NupWork &work);
    bool KeepCopy(SetupRequest &request);
    void Bytes(uint64_t done, uint64_t total, std::chrono::steady_clock::time_point since, uint64_t before = 0);
    bool CopyFromShare(const SetupRequest &request);
    bool Fetch(const ReleaseAsset &asset, const std::filesystem::path &dir, std::filesystem::path *file);
    void PointManifestAtOurs(const SetupRequest &request);
    bool UnpackPackage(const SetupRequest &request, const std::filesystem::path &file);
    bool InstallMod(const SetupRequest &request);
    bool Build(const SetupRequest &request);
    void Update(const std::function<void(SetupSnapshot &)> &change);
    // Why it ends; Run says that it did, once all is cleared.
    void Fail(const std::string &code, const std::string &detail);
    void Progress(double stage_fraction);

    system::IDownloader &downloader_;
    system::IProcessLauncher &processes_;
    mutable std::mutex mutex_;
    SetupSnapshot state_;
    std::vector<SetupSnapshot::Stage> stages_;
    std::atomic<bool> cancel_{false};
    std::unique_ptr<system::IProcess> process_; // the setup running, for Cancel
    std::thread worker_;
};

} // namespace infinity::core::games
