#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/system/Process.h"

namespace infinity::core::system {

// How a game's executable is started on this computer: natively, or (on Linux) a Windows build through Proton or Wine.
struct RunnerInfo {
    enum class Kind { Native, Proton, Wine };
    Kind kind = Kind::Native;
    std::string id;       // stable, saved per game: "native", "proton:GE-Proton9-20", "wine:system"
    std::string name;     // what the player reads: "Proton 9.0 (Steam)", "GE-Proton9-20", "Wine 10.0"
    std::string version;  // "9.0-4", "10.0"
    std::string path;     // the proton script / wine binary ("" native)
};

class IRunner {
  public:
    virtual ~IRunner() = default;
    virtual const RunnerInfo &Info() const = 0;
    // Whether it can start this executable (a .exe needs Proton/Wine on Linux; a Linux ELF needs Native).
    virtual bool CanRun(const std::string &executable) const = 0;
    // The process to start for spec: the same spec natively; on Proton "proton run <exe>" with
    // STEAM_COMPAT_DATA_PATH = prefix_dir and STEAM_COMPAT_CLIENT_INSTALL_PATH set; on Wine WINEPREFIX = prefix_dir.
    // prefix_dir: the game's own prefix folder (made when missing).
    virtual ProcessSpec Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const = 0;
    // The %APPDATA% a program it starts has, as a folder of this computer ("" the computer's own: nothing is wrapped).
    virtual std::string AppData(const std::string &prefix_dir) const = 0;
};

// What the machine scan found: the runners there are, best first, and the facts the checklist needs.
struct SystemReport {
    std::string os;               // "Windows 11 10.0.26300", "SteamOS 3.7 (Linux 6.11)"
    bool steam_deck = false;      // the Deck, or gamescope / Steam's Game Mode
    bool gamescope = false;
    std::string cpu;              // its name
    bool avx2 = false;
    int threads = 0;
    uint64_t memory_bytes = 0;    // physical RAM
    std::vector<std::string> steam_roots;  // where Steam is installed (Linux: native and Flatpak)
    std::vector<RunnerInfo> runners;       // Native first, then Proton (GE before Valve, newest first), then Wine
};

// Finds what the computer has. Scan reads files and runs nothing that takes long (a "wine --version" at most).
class ISystemProbe {
  public:
    virtual ~ISystemProbe() = default;
    virtual SystemReport Scan() = 0;
    // A runner by its id, among those Scan found; null when it is gone.
    virtual std::unique_ptr<IRunner> MakeRunner(const RunnerInfo &info) = 0;
};

} // namespace infinity::core::system
