#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/RecompManifest.h"
#include "core/system/Download.h"
#include "core/system/Process.h"

namespace infinity::core::games {

// A Switch game's NSP files (the game and its update) made into the folder a recomp's setup takes as the player's
// copy: exefs/ and romfs/ with the update applied. For any game whose infinity.json has "nsp_copy". The work is
// nstool's (https://github.com/jakcron/nstool, MIT), downloaded pinned the first time, with the player's own prod.keys,
// which stay where they are and are only ever given to nstool on this computer.

// The files it needs, as inputs the game page asks for in turn; their label and help are the texts "<id>.title" and
// "<id>.help".
inline constexpr const char *kNspKeys = "nsp.keys";
inline constexpr const char *kNspGame = "nsp.game";
inline constexpr const char *kNspUpdate = "nsp.update";
std::vector<ManifestInput> NspInputs(const NspCopy &copy);

// Whether nstool runs on this computer.
bool NspToolAvailable(Platform host);

// One file of an NSP (a PFS0 archive): its name and where it is.
struct NspFile {
    std::string name;
    uint64_t offset = 0, size = 0;
};
// What an NSP holds; nullopt when it is none, or is cut short.
std::optional<std::vector<NspFile>> ListNsp(const std::filesystem::path &nsp);

// What nstool says of an NCA (one content of an NSP).
struct NcaFacts {
    bool program = false;    // the game's code and files
    std::string title_id;    // "010093801237c000"
    bool needs_base = false; // an update: its files are patches of the game's
    bool readable = false;   // the keys open it
};
NcaFacts ParseNcaInfo(const std::vector<std::string> &lines);

class NspExtractor {
  public:
    struct Request {
        InputPaths files;                // by the ids above
        std::string title_id;            // the game the NSPs must be ("" any)
        std::filesystem::path work;      // made, filled and the caller's to remove: the copy is in it
        std::filesystem::path tools;     // where nstool is kept
        std::filesystem::path downloads;
        Platform host = Platform::WindowsX64;
    };
    struct Fault {
        std::string code;   // "setup.error.<code>": nsp-keys, nsp-file, nsp-read, download, hash, disk, missing, cancelled
        std::string detail;
    };
    // How far (0..1), and the step: "nsp-copy", "nsp-merge".
    using Progress = std::function<void(double fraction, const std::string &step)>;

    NspExtractor(system::IDownloader &downloader, system::IProcessLauncher &processes) : downloader_(downloader), processes_(processes) {}

    // The folder with exefs/ and romfs/; nullopt with the fault set. Blocking; call from a worker.
    std::optional<std::filesystem::path> Extract(const Request &request, const Progress &progress, const std::atomic<bool> &cancel, Fault *fault);

  private:
    struct Run;
    system::IDownloader &downloader_;
    system::IProcessLauncher &processes_;
};

} // namespace infinity::core::games
