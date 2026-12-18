#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/update/UpdatePackage.h"

namespace infinity::core::update {

// Where infinity-updater is with a job, as its window shows it.
struct InstallProgress {
    enum class Stage { Waiting, Unpacking, Replacing, PostInstall, Starting, Done, Failed };
    Stage stage = Stage::Waiting;
    Stage failed_at = Stage::Waiting; // Failed: the stage that failed
    double progress = -1;             // the stage's, 0..1; below 0: not counted
    std::string detail;               // the file or the step at work
    std::string error;                // Failed: why (English, for the log)
    bool rolled_back = false;         // Failed: the version that was there is back in place
    uint64_t revision = 0;
};

// What the install does outside the files: it waits for the launcher to end and starts it again. Tests fake it.
class IInstallHost {
  public:
    virtual ~IInstallHost() = default;
    // true once the process ended (or was never there); false when it still runs after timeout_ms.
    virtual bool WaitForExit(int64_t pid, int timeout_ms) = 0;
    // Starts a program that outlives this one. false with error when it could not.
    virtual bool Start(const std::filesystem::path &program, const std::vector<std::string> &args, std::string *error) = 0;
};

// The host for this computer: the launcher's process waited for by its id; a program started apart from this one.
class NativeInstallHost final : public IInstallHost {
  public:
    bool WaitForExit(int64_t pid, int timeout_ms) override;
    bool Start(const std::filesystem::path &program, const std::vector<std::string> &args, std::string *error) override;
};

// Installs a launcher update in place: waits for the launcher to close, unpacks the package beside the data
// (data/updates/staged), puts each file in its place (the one there kept as ".old" until the end), runs the release's
// post-install steps, removes what the update left, and starts the launcher again. A failure before the launcher is
// started puts every file back as it was.
class UpdateInstaller {
  public:
    UpdateInstaller(UpdateJob job, IInstallHost &host);
    ~UpdateInstaller();
    UpdateInstaller(const UpdateInstaller &) = delete;
    UpdateInstaller &operator=(const UpdateInstaller &) = delete;

    void Start();        // Run on a thread of its own
    bool Run();          // the whole install, on the caller's thread; true when Done
    InstallProgress Snapshot() const;
    const UpdateJob &Job() const { return job_; }
    // After a failure: the launcher started as it is now (the old one, when the files were put back).
    bool StartLauncher(std::string *error);

  private:
    struct Placed {
        std::filesystem::path dest, backup; // backup empty: nothing was there
    };
    template <typename F> void Set(F &&change);
    bool Fail(const std::string &error, bool roll_back);
    void RollBack();
    bool Unpack(std::vector<std::pair<std::filesystem::path, std::filesystem::path>> *files, UpdateManifest *manifest);
    bool Replace(const std::vector<std::pair<std::filesystem::path, std::filesystem::path>> &files);
    void CleanUp();

    UpdateJob job_;
    IInstallHost &host_;
    std::filesystem::path staged_;
    std::vector<Placed> placed_;
    mutable std::mutex mutex_;
    InstallProgress snapshot_;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

} // namespace infinity::core::update
