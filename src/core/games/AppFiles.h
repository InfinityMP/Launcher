#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/system/Archive.h"
#include "core/system/Download.h"

namespace infinity::core::games {

// A file an app has beside the game: one of its tools, or the program for a console (AppExtras.h). Each has a folder of its own,
// named by the two. One with a SHA-256 is held to it.
struct AppFile {
    std::string app, id;
    ReleaseAsset file;
};

// What of it is on this computer.
struct AppFileHere {
    bool here = false;              // some version of it
    bool latest = false;            // the one asked about
    std::filesystem::path folder;
    std::filesystem::path program;  // what can be started of it on this system; empty: nothing
};

struct AppFilesSnapshot {
    enum class Phase { Idle, Downloading, Unpacking, Ready, Failed };
    Phase phase = Phase::Idle;
    std::string app, id;            // what it is about
    uint64_t received = 0, total = 0; // total 0: not known
    std::string error;              // Failed; "" when the player stopped it
    bool Busy() const { return phase == Phase::Downloading || phase == Phase::Unpacking; }
    bool About(const AppFile &f) const { return app == f.app && id == f.id; }
};

class IAppFiles {
  public:
    virtual ~IAppFiles() = default;
    // Downloads it, over the version that is there. One at a time: false while one comes.
    virtual bool Fetch(const AppFile &file) = 0;
    virtual void Cancel() = 0;
    virtual AppFilesSnapshot Snapshot() const = 0;
    virtual AppFileHere Here(const AppFile &file) = 0;
    // Starts its program, which goes on by itself. false: it could not be.
    virtual bool Run(const AppFile &file) = 0;
};

// Whether a file of that name is a program of the system: an .exe on Windows, an .AppImage on Linux.
bool IsProgramOf(std::string_view name, Platform system);
// The program to start of what an archive holds: the one nearest its top, and of those the largest (an uninstaller or a crash
// reporter beside it is smaller). "" none.
std::string ProgramIn(const std::vector<system::ArchiveEntry> &entries, Platform system);

// In <root>/<app>/<id>, with a note beside it of what it is. An archive is unpacked there; a newer version goes over the one before,
// so that what the program keeps beside itself stays.
class AppFiles final : public IAppFiles {
  public:
    using Start = std::function<bool(const std::filesystem::path &program)>;
    AppFiles(system::IDownloader &downloader, std::filesystem::path root, Platform system, Start start);
    ~AppFiles() override;
    AppFiles(const AppFiles &) = delete;
    AppFiles &operator=(const AppFiles &) = delete;

    bool Fetch(const AppFile &file) override;
    void Cancel() override { cancel_ = true; }
    AppFilesSnapshot Snapshot() const override;
    AppFileHere Here(const AppFile &file) override;
    bool Run(const AppFile &file) override;
    void Wait() const; // until none comes (tests)

  private:
    struct Note { // of the version that is there
        std::string repo, tag, name, sha256;
        std::string program; // in its folder ("" none)
        bool unpacked = false;
    };
    std::filesystem::path Folder(const AppFile &f) const;
    std::filesystem::path NoteFile(const AppFile &f) const;
    std::optional<Note> ReadNote(const AppFile &f) const;
    void Work();
    std::string Take(const AppFile &f); // why it failed; "" it is there

    system::IDownloader &downloader_;
    const std::filesystem::path root_;
    const Platform system_;
    const Start start_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, idle_;
    std::optional<AppFile> queued_;
    bool busy_ = false, stop_ = false;
    std::atomic<bool> cancel_{false};
    AppFilesSnapshot now_;
    std::map<std::pair<std::string, std::string>, std::optional<Note>> notes_; // as read; asked for every frame
    std::thread worker_;
};

} // namespace infinity::core::games