#include "core/system/Runners.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <thread>

#include "core/platform/Paths.h"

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

#if !defined(_WIN32)
std::string FindOnPath(const std::string &name) {
    const char *path = std::getenv("PATH");
    if (!path) return {};
    std::stringstream dirs(path);
#if defined(_WIN32)
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::string dir;
    std::error_code ec;
    while (std::getline(dirs, dir, sep))
        if (!dir.empty() && fs::is_regular_file(fs::path(dir) / name, ec)) return platform::ToUtf8(fs::path(dir) / name);
    return {};
}
#endif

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

std::vector<RunnerInfo> FindProtons(const fs::path &steam_root) {
    std::vector<RunnerInfo> out;
    std::error_code ec;
    for (const fs::path &base : {steam_root / "steamapps" / "common", steam_root / "compatibilitytools.d"}) {
        if (!fs::is_directory(base, ec)) continue;
        for (const auto &entry : fs::directory_iterator(base, ec)) {
            const fs::path script = entry.path() / "proton";
            if (!fs::is_regular_file(script, ec)) continue;
            const std::string folder = platform::ToUtf8(entry.path().filename());
            RunnerInfo r;
            r.kind = RunnerInfo::Kind::Proton;
            r.path = platform::ToUtf8(script);
            r.version = ParseProtonVersionFile(ReadSmall(entry.path() / "version"));
            if (r.version.empty()) r.version = folder;
            r.name = folder;
            r.id = "proton:" + folder;
            out.push_back(std::move(r));
        }
    }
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
    const char *deck = std::getenv("SteamDeck");
    report.steam_deck = (deck && std::string(deck) == "1") || ReadSmall("/etc/os-release").find("ID=steamos") != std::string::npos;
    report.gamescope = std::getenv("GAMESCOPE_WAYLAND_DISPLAY") != nullptr;
#endif
    report.runners.push_back(NativeRunner().Info());

#if !defined(_WIN32)
    // Steam: native, the ~/.steam links, and the Flatpak's (its Protons run outside the sandbox too)
    const fs::path home = platform::EnvPath("HOME");
    std::vector<fs::path> roots;
    if (!home.empty())
        roots = {home / ".local/share/Steam", home / ".steam/steam", home / ".steam/root",
                 home / ".var/app/com.valvesoftware.Steam/.local/share/Steam"};
    std::error_code ec;
    std::vector<fs::path> seen;
    for (const fs::path &root : roots) {
        if (!fs::is_directory(root, ec)) continue;
        const fs::path real = fs::canonical(root, ec);
        if (ec || std::find(seen.begin(), seen.end(), real) != seen.end()) continue;
        seen.push_back(real);
        report.steam_roots.push_back(platform::ToUtf8(real));
        for (RunnerInfo &r : FindProtons(real)) report.runners.push_back(std::move(r));
    }
    if (const std::string wine = FindOnPath("wine"); !wine.empty()) {
        RunnerInfo r;
        r.kind = RunnerInfo::Kind::Wine;
        r.id = "wine:system";
        r.name = "Wine";
        r.path = wine;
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
