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
#include "core/update/LatestReleases.h"

namespace infinity::core::games {

// A file an app has beside the game: one of its tools, or the program for a console (ListedFile). Each has a folder of its own,
// named by the two.
struct AppFile {
    std::string app, id;
    std::string repo, name; // of its repository's latest release, the file with `name` in its own
    bool program = false;   // unpacked when it is an archive, and started; else kept as it came
};

// What of it is on this computer.
struct AppFileHere {
    bool here = false;
    std::filesystem::path folder;
    std::filesystem::path program;  // what can be started of it on this system; empty: nothing
    std::string tag, sha256;        // the release it came from, and what GitHub said its file was then ("": it did not)
};

struct AppFilesSnapshot {
    enum class Phase { Idle, Checking, Downloading, Unpacking, Ready, Failed }; // Checking: which release is the latest
    Phase phase = Phase::Idle;
    std::string app, id;            // what it is about
    uint64_t received = 0, total = 0; // total 0: not known
    std::string error;              // Failed; "" when the player stopped it
    bool Busy() const { return phase == Phase::Checking || phase == Phase::Downloading || phase == Phase::Unpacking; }
    bool About(const AppFile &f) const { return app == f.app && id == f.id; }
};

class IAppFiles {
  public:
    virtual ~IAppFiles() = default;
    // Downloads it from the latest release, over the one that is there. One at a time: false while one comes.
    virtual bool Fetch(const AppFile &file) = 0;
    virtual void Cancel() = 0;
    virtual AppFilesSnapshot Snapshot() const = 0;
    virtual AppFileHere Here(const AppFile &file) = 0;
    // Starts its program, which goes on by itself. false: it could not be.
    virtual bool Run(const AppFile &file) = 0;
    // The same for a program that came with the game (InsideOf).
    virtual bool RunAt(const std::filesystem::path &program) = 0;
};

// Whether a file of that name is a program of the system: an .exe on Windows, an .AppImage on Linux.
bool IsProgramOf(std::string_view name, Platform system);
// The program to start of what an archive holds: the one nearest its top, and of those the largest (an uninstaller or a crash
// reporter beside it is smaller). "" none.
std::string ProgramIn(const std::vector<system::ArchiveEntry> &entries, Platform system);

// Of a release's files, the one named so, else the shortest name with it in (its .sha256 or .zsync is longer); any case. null: none.
// program_for: only what that system can start, or an archive: "Kart" is Kart-Setup.exe on Windows, though Kart.AppImage is shorter.
const update::ReleaseAsset *FileWith(const update::Release &release, std::string_view name, std::optional<Platform> program_for = {});

// The one here against the latest release, which may carry the very same file again: that is no update.
struct AppFileUpdate {
    bool other = false;  // the latest release has another
    std::string version; // of the one here; the latest's when that has the same file
};
// GitHub's digests tell; without them, a newer version is another. A release older than the one here (an answer kept from before
// it came) or without the file is none.
AppFileUpdate CompareWith(const update::Release &latest, const AppFile &file, const AppFileHere &here, Platform system);

// In <root>/<app>/<id>, with a note beside it of what it is. A program's archive is unpacked there; a newer version goes over the one before,
// so that what the program keeps beside itself stays.
class AppFiles final : public IAppFiles {
  public:
    using Start = std::function<bool(const std::filesystem::path &program)>;
    AppFiles(system::IDownloader &downloader, update::LatestReleases::SourceFor releases, std::filesystem::path root, Platform system, Start start);
    ~AppFiles() override;
    AppFiles(const AppFiles &) = delete;
    AppFiles &operator=(const AppFiles &) = delete;

    bool Fetch(const AppFile &file) override;
    void Cancel() override { cancel_ = true; }
    AppFilesSnapshot Snapshot() const override;
    AppFileHere Here(const AppFile &file) override;
    bool Run(const AppFile &file) override;
    bool RunAt(const std::filesystem::path &program) override;
    void Wait() const; // until none comes (tests)

  private:
    struct Note { // of what is there
        std::string repo, wanted, file, tag; // the name listed, the file it was, and its release
        std::string program; // in its folder ("" none)
        bool unpacked = false;
        std::string sha256; // the release's word for it, to know the same file in another release; nothing is checked against it
    };
    std::filesystem::path Folder(const AppFile &f) const;
    std::filesystem::path NoteFile(const AppFile &f) const;
    std::optional<Note> ReadNote(const AppFile &f) const;
    void Work();
    std::string Take(const AppFile &f); // why it failed; "" it is there

    system::IDownloader &downloader_;
    const update::LatestReleases::SourceFor releases_;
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