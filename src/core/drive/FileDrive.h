#pragma once

// The file drive: the player's own web server listing, in one JSON file, where each game's files are (its copy, its
// update, the keys), so setting a game up downloads them instead of asking the player to find them.
//
// drive.json:
//   {
//     "format": 1,
//     "shared": { "switch.prod-keys": "keys/prod.keys" },
//     "games": {
//       "ssbu": {
//         "game": { "url": "ssbu/Super Smash Bros.zip", "kind": "archive", "path": "Super Smash Bros" },
//         "titlekeys": "keys/title.keys"
//       },
//       "mkw": { "nsp.game": "mkw/Mario Kart World.nsp", "nsp.update": { "url": "mkw/update.nsp", "sha256": "..." } }
//     }
//   }
// A game's files are named by the inputs its setup asks for: "game" (the copy), the recipe's own ("prodkeys"), and for a
// game whose copy may be NSP files nsp.game, nsp.update and nsp.keys. "shared" serves an input every game that names it
// shares ("switch.prod-keys"). A file is its address (relative ones from drive.json's own), or an object: url; kind
// "file" (default: used as it is), "archive" (zip, 7z, tar...: unpacked into a folder, "path" naming the file or folder in
// it that is the input) or "nsp" (an NSP the launcher extracts: the copy as NSP files); name (the file's name here);
// size and sha256 (checked when given).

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
#include <vector>

#include "core/games/RecompManifest.h"
#include "core/system/Download.h"

namespace infinity::core::drive {

enum class DriveKind { File, Archive, Nsp };

struct DriveFile {
    std::string url;  // absolute: http(s)
    DriveKind kind = DriveKind::File;
    std::string name; // its file name here (the url's last part by default)
    std::string path; // Archive: the file or folder in it that is the input ("": the whole of it)
    std::string sha256;
    uint64_t size = 0;
};

struct FileDrive {
    std::map<std::string, std::map<std::string, DriveFile>> games; // by game id, then input id
    std::map<std::string, DriveFile> shared;                      // by shared name ("switch.prod-keys")
};

// The drive's address as typed made whole: http:// when no scheme is given (a server at home), drive.json added to one
// that names a folder. "" when it is not one (another scheme, spaces, a user in it).
std::string DriveAddress(std::string_view typed);
// url read from base (drive.json's address): an absolute http(s) url as it is, "/x" from base's host, else beside base.
// Spaces and characters a URL cannot carry are %-encoded. "" for another scheme.
std::string ResolveUrl(const std::string &base, std::string_view url);
// drive.json read; nothing with error set when it is not one. A file whose url, name or path is unsafe is left out.
std::optional<FileDrive> ParseFileDrive(std::string_view json, const std::string &base, std::string *error);

// What the drive has of what a game's setup asks for.
struct DrivePlan {
    std::optional<DriveFile> copy;           // the copy ("game"); with nsp, nsp.game
    bool nsp = false;                        // the copy is the game's NSP files: nsp.game (and nsp.update, nsp.keys in inputs)
    std::map<std::string, DriveFile> inputs; // the others, by input id
    bool Covers() const { return copy.has_value(); }
};
// wanted: the recomp's inputs besides the copy (each with its shared name); nsp_inputs: the NSP copy's inputs (empty
// when the game's copy cannot be NSP files). The copy as it is first; its NSP files when the drive has those instead.
DrivePlan PlanFromDrive(const FileDrive &drive, std::string_view game_id, const std::vector<games::ManifestInput> &wanted,
                        const std::vector<games::ManifestInput> &nsp_inputs);

// The drive's fetch of a game's files, as far as it went.
struct DriveSnapshot {
    enum class Phase { Idle, Checking, Downloading, Unpacking, Ready, NotFound, Failed };
    Phase phase = Phase::Idle;
    std::string game_id;
    int file = 0, files = 0;      // the one coming (1-based), of how many
    std::string name;             // its name
    uint64_t received = 0, total = 0; // every file together (total 0: not known)
    double bytes_per_second = 0;
    int retry = 0;                // the attempt again after a dropped connection (0: the first)
    std::string error;            // Failed (and NotFound: why, for the log)
    // Ready: where they are
    std::filesystem::path copy;   // the copy (a file or folder; nsp: the game's NSP)
    bool nsp = false;
    games::InputPaths inputs;     // the others, by input id (nsp: nsp.update, nsp.keys among them)
    uint64_t revision = 0;
};

struct DriveRequest {
    std::string game_id, address;               // address: DriveAddress's
    std::vector<games::ManifestInput> wanted;   // as PlanFromDrive's
    std::vector<games::ManifestInput> nsp_inputs;
    std::filesystem::path folder;               // where the game's files go (kept for the next setup)
};

class IFileDriveFetch {
  public:
    virtual ~IFileDriveFetch() = default;
    // Asks the drive for a game's files and downloads what it has (one fetch at a time: false while one runs).
    virtual bool Fetch(DriveRequest request) = 0;
    virtual DriveSnapshot Snapshot() const = 0;
    virtual void Cancel() = 0;
    // The answer taken: back to Idle.
    virtual void Clear() = 0;
};

// One thread: drive.json, then each file in turn, resumed where a dropped connection (or a run before) left it and tried
// again up to five times; an archive unpacked once it is checked. A file already here from the same address (and size)
// is not downloaded again.
class FileDriveFetch final : public IFileDriveFetch {
  public:
    // get: the drive's JSON at an address (nothing with error set when it did not come); HTTP by default
    using Get = std::function<std::optional<std::string>(const std::string &url, std::string *error)>;
    explicit FileDriveFetch(system::IDownloader &downloader, Get get = {});
    ~FileDriveFetch() override;
    FileDriveFetch(const FileDriveFetch &) = delete;
    FileDriveFetch &operator=(const FileDriveFetch &) = delete;

    bool Fetch(DriveRequest request) override;
    DriveSnapshot Snapshot() const override;
    void Cancel() override { cancel_ = true; }
    void Clear() override;
    // Blocks until no fetch runs (tests).
    void Wait() const;

  private:
    void Work();
    void Run(const DriveRequest &request);
    // the file downloaded (and unpacked) into folder: the input's path, or nothing with error set
    std::optional<std::filesystem::path> Take(const DriveFile &file, const std::filesystem::path &folder, uint64_t before, std::string *error);
    template <typename F> void Set(F &&change);

    system::IDownloader &downloader_;
    Get get_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, idle_;
    std::optional<DriveRequest> queued_;
    bool busy_ = false, stop_ = false;
    std::atomic<bool> cancel_{false};
    DriveSnapshot snapshot_;
    std::thread worker_;
};

// The drive's JSON at an address, http too (at most 4 MB).
std::optional<std::string> HttpDriveGet(const std::string &url, std::string *error);

// A drive.json listing every game of the catalogue with the inputs its setup asks for, each address left to fill:
// what --drive-template prints.
struct DriveTemplateGame {
    std::string id, name;
    std::vector<games::ManifestInput> inputs; // the copy first
    bool nsp = false;                          // its copy may be NSP files
};
std::string DriveTemplate(const std::vector<DriveTemplateGame> &games);

} // namespace infinity::core::drive
