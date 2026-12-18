#include "core/system/Runners.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>

#include "core/platform/Paths.h"
#include "core/platform/SteamSession.h"
#include "core/system/SteamInstalls.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

extern "C" {
#include "plat_files.h"
}

namespace infinity::core::system {

namespace fs = std::filesystem;

namespace {

bool EndsWithExe(const std::string &path) {
    if (path.size() < 4) return false;
    std::string ext = path.substr(path.size() - 4);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".exe";
}

std::string ReadSmall(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// Compares versions by their numbers in order ("9.0-203" > "8.0-5"; "10" > "9").
bool NewerVersion(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        while (i < a.size() && !std::isdigit(static_cast<unsigned char>(a[i]))) ++i;
        while (j < b.size() && !std::isdigit(static_cast<unsigned char>(b[j]))) ++j;
        unsigned long x = 0, y = 0;
        while (i < a.size() && std::isdigit(static_cast<unsigned char>(a[i]))) x = x * 10 + static_cast<unsigned long>(a[i++] - '0');
        while (j < b.size() && std::isdigit(static_cast<unsigned char>(b[j]))) y = y * 10 + static_cast<unsigned long>(b[j++] - '0');
        if (x != y) return x > y;
    }
    return false;
}

int Rank(const RunnerInfo &r) {
    switch (r.kind) {
    case RunnerInfo::Kind::Native: return 0;
    case RunnerInfo::Kind::Proton: return r.name.find("GE-Proton") != std::string::npos ? 1 : 2;
    case RunnerInfo::Kind::Wine: return 3;
    }
    return 4;
}

} // namespace

// ---- runners

NativeRunner::NativeRunner() {
    info_.kind = RunnerInfo::Kind::Native;
    info_.id = "native";
    info_.name = "Native";
}

bool NativeRunner::CanRun(const std::string &executable) const {
#if defined(_WIN32)
    return EndsWithExe(executable);
#else
    return !EndsWithExe(executable);
#endif
}

ProcessSpec NativeRunner::Wrap(const ProcessSpec &spec, const std::string &) const { return spec; }
std::string NativeRunner::AppData(const std::string &) const { return {}; }

ProtonRunner::ProtonRunner(RunnerInfo info, std::string steam_root) : info_(std::move(info)), steam_root_(std::move(steam_root)) {}

bool ProtonRunner::CanRun(const std::string &executable) const { return EndsWithExe(executable); }

ProcessSpec ProtonRunner::Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const {
    std::error_code ec;
    fs::create_directories(platform::FromUtf8(prefix_dir), ec);
    ProcessSpec out = spec;
    out.program = info_.path;
    out.args = {"run", spec.program};
    out.args.insert(out.args.end(), spec.args.begin(), spec.args.end());
    out.env["STEAM_COMPAT_DATA_PATH"] = prefix_dir;
    out.env["STEAM_COMPAT_CLIENT_INSTALL_PATH"] = steam_root_;
    out.env["SteamGameId"] = "0"; // Proton's own fixes look it up: none for a non-Steam game
    out.env["PROTON_USE_WINED3D"] = "0";
    return out;
}

std::string ProtonRunner::AppData(const std::string &prefix_dir) const { return prefix_dir + "/pfx/drive_c/users/steamuser/AppData/Roaming"; }

WineRunner::WineRunner(RunnerInfo info) : info_(std::move(info)) {}

bool WineRunner::CanRun(const std::string &executable) const { return EndsWithExe(executable); }

ProcessSpec WineRunner::Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const {
    std::error_code ec;
    fs::create_directories(platform::FromUtf8(prefix_dir), ec);
    ProcessSpec out = spec;
    out.program = info_.path;
    out.args = {spec.program};
    out.args.insert(out.args.end(), spec.args.begin(), spec.args.end());
    out.env["WINEPREFIX"] = prefix_dir;
    out.env["WINEDEBUG"] = "-all";
    return out;
}

std::string WineRunner::AppData(const std::string &prefix_dir) const {
    const char *user = std::getenv("USER"); // the Windows user Wine makes
    return prefix_dir + "/drive_c/users/" + (user && *user ? user : "user") + "/AppData/Roaming";
}

// ---- the scan

void SortRunners(std::vector<RunnerInfo> &runners) {
    std::stable_sort(runners.begin(), runners.end(), [](const RunnerInfo &a, const RunnerInfo &b) {
        if (Rank(a) != Rank(b)) return Rank(a) < Rank(b);
        const bool ea = a.name.find("Experimental") != std::string::npos, eb = b.name.find("Experimental") != std::string::npos;
        if (ea != eb) return ea;
        return NewerVersion(a.version, b.version);
    });
}

std::string ParseProtonVersionFile(const std::string &text) {
    std::istringstream in(text);
    std::string stamp, version;
    in >> stamp >> version;
    if (version.rfind("proton-", 0) == 0) version.erase(0, 7);
    return version;
}

std::vector<RunnerInfo> FindProtonsIn(const fs::path &folder) {
    std::vector<RunnerInfo> out;
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) return out;
    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        const fs::path script = entry.path() / "proton";
        if (!fs::is_regular_file(script, ec)) continue;
        const std::string name = platform::ToUtf8(entry.path().filename());
        RunnerInfo r;
        r.kind = RunnerInfo::Kind::Proton;
        r.path = platform::ToUtf8(script);
        r.version = ParseProtonVersionFile(ReadSmall(entry.path() / "version"));
        if (r.version.empty()) r.version = name;
        r.name = name;
        r.id = "proton:" + name;
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<RunnerInfo> FindProtons(const fs::path &steam_root) {
    std::vector<RunnerInfo> out = FindProtonsIn(steam_root / "steamapps" / "common");
    for (RunnerInfo &r : FindProtonsIn(steam_root / "compatibilitytools.d")) out.push_back(std::move(r));
    return out;
}

SystemReport NativeSystemProbe::Scan() {
    SystemReport report;
    char os[256] = {};
    if (plat_os_text(os, sizeof os)) report.os = os;
    report.threads = static_cast<int>(std::thread::hardware_concurrency());
#if defined(__x86_64__) || defined(_M_X64)
    __builtin_cpu_init();
    report.avx2 = __builtin_cpu_supports("avx2");
#endif
#if defined(_WIN32)
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof mem;
    if (GlobalMemoryStatusEx(&mem)) report.memory_bytes = mem.ullTotalPhys;
#else
    const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page > 0) report.memory_bytes = static_cast<uint64_t>(pages) * static_cast<uint64_t>(page);
    // the Deck: Steam's flag, SteamOS, or Valve's board under another system (Bazzite started from its desktop)
    const platform::SteamSession steam = platform::CurrentSteamSession();
    report.steam_deck = steam.steam_deck || ReadSmall("/etc/os-release").find("ID=steamos") != std::string::npos ||
                        platform::SteamDeckBoard(ReadSmall("/sys/class/dmi/id/board_vendor"), ReadSmall("/sys/class/dmi/id/product_name"));
    report.gamescope = steam.gamescope;
#endif
    report.runners.push_back(NativeRunner().Info());

#if !defined(_WIN32)
    // Steam: native, the ~/.steam links, Debian's, the Flatpak's and the snap's (their Protons run outside the
    // sandbox too); the Protons of each of its libraries (one on the SD card), then the system's compatibility tools
    // (a distribution's GE-Proton package)
    auto add = [&report](std::vector<RunnerInfo> found) {
        for (RunnerInfo &r : found) {
            const bool known = std::any_of(report.runners.begin(), report.runners.end(), [&](const RunnerInfo &o) { return o.id == r.id; });
            if (!known) report.runners.push_back(std::move(r));
        }
    };
    for (const fs::path &root : ExistingSteamRoots(SteamRootCandidates(platform::EnvPath("HOME")))) {
        report.steam_roots.push_back(platform::ToUtf8(root));
        add(FindProtons(root));
        for (const fs::path &library : SteamLibraries(root))
            if (library != root) add(FindProtonsIn(library / "steamapps" / "common"));
    }
    for (const char *system : {"/usr/share/steam/compatibilitytools.d", "/usr/local/share/steam/compatibilitytools.d"}) add(FindProtonsIn(system));
    if (const fs::path wine = platform::FindOnPath("wine"); !wine.empty()) {
        RunnerInfo r;
        r.kind = RunnerInfo::Kind::Wine;
        r.id = "wine:system";
        r.name = "Wine";
        r.path = platform::ToUtf8(wine);
        report.runners.push_back(std::move(r));
    }
#endif
    SortRunners(report.runners);
    steam_roots_ = report.steam_roots;
    return report;
}

std::unique_ptr<IRunner> NativeSystemProbe::MakeRunner(const RunnerInfo &info) {
    switch (info.kind) {
    case RunnerInfo::Kind::Native: return std::make_unique<NativeRunner>();
    case RunnerInfo::Kind::Proton: {
        // the Steam root it belongs to: the one its path is under, else the first
        std::string root = steam_roots_.empty() ? std::string() : steam_roots_.front();
        for (const std::string &r : steam_roots_)
            if (info.path.rfind(r, 0) == 0) root = r;
        return std::make_unique<ProtonRunner>(info, root);
    }
    case RunnerInfo::Kind::Wine: return std::make_unique<WineRunner>(info);
    }
    return nullptr;
}

} // namespace infinity::core::system
