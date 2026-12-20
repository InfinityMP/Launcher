#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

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
    bool dismissed = false; // the player said "Not now" to this version in this run: it is not offered again by itself
    uint64_t revision = 0;
};

class IUpdates {
  public:
    virtual ~IUpdates() = default;
    virtual UpdateSnapshot Snapshot() const = 0;
    // The version running now ("0.1.1"), as the build says.
    virtual const std::string &Current() const = 0;
    // Downloads the new version and checks it (Ready: a restart installs it).
    virtual void Install() = 0;
    // "Not now" to the version offered: not offered again by itself in this run (a newer one is).
    virtual void Dismiss() = 0;
    // The version the player typed ("0.1.9"), older ones too, found on GitHub's pages (its API not asked) and
    // downloaded as an update is (Ready); Failed with the error "NOT_FOUND" when there is no such release.
    virtual void InstallVersion(const std::string & /*version*/) {}
    // As the launcher ends: a Ready update handed to infinity-updater, which waits for this process to end, installs it
    // and, with relaunch, starts the launcher again with args. true when it was started (the launcher must not restart
    // itself then).
    virtual bool HandOff(bool relaunch, const std::vector<std::string> &args) = 0;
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

// infinity-updater as this launcher carries it: beside the program (Windows, a Linux binary), in the AppImage's
// usr/bin. Empty when there is none (an older layout: the launcher then replaces itself, without post-install steps).
std::filesystem::path FindUpdater(const SelfLocation &self);

// The launcher's own updates: GitHub's latest release of its repository, asked at the start and every six hours on
// a thread of its own; downloaded when the player says so (into data/updates), then installed by infinity-updater
// once the launcher ends; RECOMPLAUNCHER=1 or a launcher it cannot replace: never.
class SelfUpdater final : public IUpdates {
  public:
    // self: where the launcher runs from (tests give one); FindSelf() when not given.
    SelfUpdater(IReleaseSource &releases, system::IDownloader &downloader, std::string current_version, std::filesystem::path data_dir,
                std::optional<SelfLocation> self = std::nullopt);
    ~SelfUpdater() override;
    SelfUpdater(const SelfUpdater &) = delete;
    SelfUpdater &operator=(const SelfUpdater &) = delete;

    UpdateSnapshot Snapshot() const override;
    const std::string &Current() const override { return current_; }
    void Install() override;
    void Dismiss() override;
    void InstallVersion(const std::string &version) override;
    bool HandOff(bool relaunch, const std::vector<std::string> &args) override;

  private:
    void Work();
    void Check();
    void Download();
    // infinity-updater can install this release: one is here, or the release carries one (checked)
    bool CanHandOff(const Release &release) const;
    // infinity-updater missing (deleted, or the launcher downloaded alone): the release's, checked against GitHub's
    // SHA-256, put back beside the program (an AppImage's: in the data folder). Asked at every check.
    void RestoreUpdater();
    template <typename F> void Set(F &&change);

    IReleaseSource &releases_;
    system::IDownloader &downloader_;
    std::string current_;
    std::filesystem::path data_dir_;
    SelfLocation self_;
    std::filesystem::path updater_;   // infinity-updater, when this launcher carries one
    std::filesystem::path package_;   // Ready with the updater: the download it installs
    std::optional<Release> release_;
    std::string dismissed_;           // the version the player said "Not now" to
    std::string typed_;               // InstallVersion's, until the worker takes it
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    UpdateSnapshot snapshot_;
    bool stop_ = false, install_ = false;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

} // namespace infinity::core::update
