#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include "core/system/Download.h"
#include "core/update/Releases.h"

namespace infinity::core::update {

// What the launcher's own update is at, as its badge shows it.
struct UpdateSnapshot {
    enum class Phase { Idle, UpToDate, Available, Downloading, Ready, Failed, Unsupported };
    Phase phase = Phase::Idle;
    std::string version;   // the new one (Available onwards)
    std::string notes;     // its release notes
    double progress = 0;   // Downloading: 0..1
    std::string error;     // Failed: for the log and the modal
    uint64_t revision = 0;
};

class IUpdates {
  public:
    virtual ~IUpdates() = default;
    virtual UpdateSnapshot Snapshot() const = 0;
    // Downloads the new version, checks it and puts it in this one's place (Ready: a restart starts it).
    virtual void Install() = 0;
};

// Where this launcher runs from, and whether it can replace itself there.
struct SelfLocation {
    std::filesystem::path file; // the program (Windows' .exe, Linux's binary or $APPIMAGE)
    bool windows = false, appimage = false;
    std::string why_not;        // "" when it can update itself; else why not (a package manager's, Flatpak, read-only)
};
SelfLocation FindSelf();

// Puts `fresh` (a checked download beside it) in the place of `file`: the old one renamed aside (".old"; Windows
// lets a running program be renamed, not replaced), the new one renamed in; on failure the old one put back. A
// ".old" a previous update left is taken away first. false with `error` when it could not.
bool SwapInPlace(const std::filesystem::path &file, const std::filesystem::path &fresh, std::string &error);
// The ".old" an update left beside the program, taken away at the next start.
void RemoveLeftover(const std::filesystem::path &file);

// The launcher's own updates: GitHub's latest release of its repository, asked at the start and every six hours on
// a thread of its own; installed when the player says so; RECOMPLAUNCHER=1 or a launcher it cannot replace: never.
class SelfUpdater final : public IUpdates {
  public:
    SelfUpdater(IReleaseSource &releases, system::IDownloader &downloader, std::string current_version);
    ~SelfUpdater() override;
    SelfUpdater(const SelfUpdater &) = delete;
    SelfUpdater &operator=(const SelfUpdater &) = delete;

    UpdateSnapshot Snapshot() const override;
    void Install() override;

  private:
    void Work();
    void Check();
    void Download();
    template <typename F> void Set(F &&change);

    IReleaseSource &releases_;
    system::IDownloader &downloader_;
    std::string current_;
    SelfLocation self_;
    std::optional<Release> release_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    UpdateSnapshot snapshot_;
    bool stop_ = false, install_ = false;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

} // namespace infinity::core::update
