#include "core/games/adapters/OpenSmash.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <memory>
#include <string_view>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

using Bytes = std::vector<uint8_t>;

// system_data.bin of 13.0.5 (CompleteSave.cs)
constexpr std::string_view kUser = "0123456789abcdeffedcba9876543210";
constexpr std::string_view kBuildId1305 = "21450C647B8C5940ED5B68218EA128FD3C5D597D"; // dump/exefs/main's
constexpr size_t kSize = 0x5B4AF8;
constexpr uint32_t kFormat = 0x1B, kVersion1305 = 0xD005;
constexpr size_t kFlags = 0x53FF40, kFighters = 74, kMilestones = 0x54FED8, kMilestonesReached = 0x5506A8, kOldDarkSamus = 0x54FEC8;
constexpr size_t kChallenges = 0x555BB8, kChallengeCount = 124;
constexpr std::array<size_t, 8> kStarters = {0, 1, 2, 3, 5, 6, 7, 8};
constexpr size_t kFighterMilestoneLast = 65; // 0 and 2..65
constexpr std::array<size_t, 2> kBoardMilestones = {133, 134};

struct Mask {
    size_t at;
    std::string_view hex;
};
constexpr std::string_view kSongs =
    "ffffffffdfffff7cfdfeffebffbfffffbfcbdf8984df7ffffffffffffffffdfffffffffffffffbfffffffffffffffbffffffffffffffa3ea3ff8fefff9ffffffffff0100000000000000"
    "b0ffbafffeff0b3effff7f00ffffffffffffffffff01b0fffffffff3ff0f8e0ffef7fbe5bfaaaaaaaaaaaaca377f1d53eaff679ce37fffbeefffe5fe25f8f7dfff03";
constexpr Mask kMasks[] = {
    {0x1D0, kSongs},                        // the base game's songs, owned
    {0x5B45DC, kSongs},                     // and known
    {0x20, "ffffffffffffffffff7f"},         // the Mii fighters' hats that are not add-ons
    {0x54, "ffffffffffffffffffffffff"},     // and their outfits
    {0x30C, "ff01"},                        // the Vault's movies
    {0x310, "ffffffffffffff0f"},            // the pages a mode shows the first time
    {0x328, "10"},                          // the Spirit Board's notice
};

uint32_t U32(const Bytes &d, size_t at) {
    return d[at] | static_cast<uint32_t>(d[at + 1]) << 8 | static_cast<uint32_t>(d[at + 2]) << 16 | static_cast<uint32_t>(d[at + 3]) << 24;
}
uint64_t U64(const Bytes &d, size_t at) { return U32(d, at) | static_cast<uint64_t>(U32(d, at + 4)) << 32; }
void Put64(Bytes &d, size_t at, uint64_t v) {
    for (size_t i = 0; i < 8; ++i) d[at + i] = static_cast<uint8_t>(v >> (8 * i));
}

std::vector<size_t> FighterMilestones() {
    std::vector<size_t> out{0};
    for (size_t m = 2; m <= kFighterMilestoneLast; ++m) out.push_back(m);
    return out;
}

// The dated record the game writes for a milestone.
uint64_t MilestoneRecord(const std::tm &t, uint64_t how) {
    auto at = [](int v, int shift) { return static_cast<uint64_t>(v) << shift; };
    return at(t.tm_year + 1900, 0) | at(t.tm_mon + 1, 12) | at(t.tm_mday, 16) | at(t.tm_hour, 21) | at(t.tm_min, 26) | at(t.tm_sec, 32) |
           how << 48 | 1ull << 63;
}

int SetBits(Bytes &d, size_t at, uint8_t bits) {
    const uint8_t add = bits & static_cast<uint8_t>(~d[at]);
    d[at] |= add;
    int n = 0;
    for (unsigned b = add; b; b &= b - 1) ++n;
    return n;
}

int SetMask(Bytes &d, const Mask &mask) {
    int n = 0;
    for (size_t i = 0; 2 * i < mask.hex.size(); ++i) {
        unsigned bits = 0;
        std::from_chars(mask.hex.data() + 2 * i, mask.hex.data() + 2 * i + 2, bits, 16);
        n += SetBits(d, mask.at + i, static_cast<uint8_t>(bits));
    }
    return n;
}

template <class List> int MarkMilestones(Bytes &d, const List &which, uint64_t record) {
    int n = 0;
    for (const size_t m : which) {
        const size_t at = kMilestones + 8 * m;
        const bool has = U64(d, at) != 0;
        if (!has) Put64(d, at, record);
        if (SetBits(d, kMilestonesReached + m / 8, static_cast<uint8_t>(1u << (m % 8))) || !has) ++n;
    }
    return n;
}

int UnlockFighters(Bytes &d) {
    int order = 0, n = 0;
    for (size_t f = 0; f < kFighters; ++f) order = std::max<int>(order, d[kFlags + 8 * f + 4]);
    for (size_t f = 0; f < kFighters; ++f) {
        const size_t at = kFlags + 8 * f;
        if (d[at] == 1) continue;
        if (d[at + 4] == 0 && order < 255) d[at + 4] = static_cast<uint8_t>(++order); // the order they were met
        d[at] = 1;
        d[at + 1] = d[at + 2] = d[at + 3] = 0; // no challenger left to rematch
        ++n;
    }
    return n;
}

// A record OpenSmash's unlock tool wrote before 0.6.0 outside the table, which the game keeps 0.
int RepairOldRecord(Bytes &d) {
    const uint64_t old = U64(d, kOldDarkSamus);
    if (old >> 63 != 1 || (old >> 48 & 0xFF) != 3) return 0;
    Put64(d, kOldDarkSamus, 0);
    return 1;
}

// ---- the save on disk

bool SettingOn(const fs::path &install, const char *name) {
    std::ifstream in(install / "config" / name, std::ios::binary);
    std::string word;
    if (!(in >> word)) return true;
    std::transform(word.begin(), word.end(), word.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return !word.starts_with("off");
}

std::optional<Bytes> ReadAll(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    Bytes out{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) return std::nullopt;
    return out;
}

bool WriteAll(const fs::path &file, const Bytes &data) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    return !out.fail();
}

// The id of the game version built in the install ("" unreadable).
std::string MainBuildId(const fs::path &install) {
    std::ifstream in(install / "dump" / "exefs" / "main", std::ios::binary);
    std::array<char, 0x60> head{};
    if (!in.read(head.data(), head.size()) || std::string_view(head.data(), 4) != "NSO0") return {};
    std::string id;
    for (size_t i = 0x40; i < head.size(); ++i) {
        constexpr std::string_view digits = "0123456789ABCDEF";
        const auto b = static_cast<uint8_t>(head[i]);
        id += digits[b >> 4], id += digits[b & 15];
    }
    id.erase(id.find_last_not_of('0') + 1);
    return id;
}

bool Alive(long pid) {
#ifdef _WIN32
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process) return GetLastError() == ERROR_ACCESS_DENIED; // one we may not look at is running
    const bool alive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return alive;
#else
    return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno != ESRCH;
#endif
}

// The game of this install runs: the folder it mounts its save in is a live process's, or (Windows) its program runs.
bool GameRuns(const fs::path &install) {
    std::error_code ec;
    const std::string work = std::string(kUser) + ".work.";
    for (fs::directory_iterator it(install / "save", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = platform::ToUtf8(it->path().filename());
        long pid = 0;
        if (name.starts_with(work) && std::from_chars(name.data() + work.size(), name.data() + name.size(), pid).ec == std::errc() && pid > 0 && Alive(pid))
            return true;
    }
#ifdef _WIN32
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    bool runs = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL found = Process32FirstW(all, &entry); found && !runs; found = Process32NextW(all, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"ssbu.exe") != 0 && _wcsicmp(entry.szExeFile, L"ssbu_new.exe") != 0) continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t path[1024];
        DWORD length = 1024;
        if (QueryFullProcessImageNameW(process, 0, path, &length)) runs = fs::equivalent(fs::path(path).parent_path(), install / "build", ec);
        CloseHandle(process);
    }
    CloseHandle(all);
    return runs;
#else
    return false;
#endif
}

// The lock the game holds while it writes its saves (its runtime/hle_fs.c).
class SaveLock {
  public:
    explicit SaveLock([[maybe_unused]] const fs::path &save_dir) {
#ifdef _WIN32
        mutex_ = CreateMutexW(nullptr, FALSE, L"Local\\ssbu-save-journal");
        const DWORD got = mutex_ ? WaitForSingleObject(mutex_, 3000) : WAIT_FAILED;
        held_ = got == WAIT_OBJECT_0 || got == WAIT_ABANDONED;
#else
        fs::path file = save_dir;
        file += ".lock";
        file_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        held_ = file_ >= 0 && ::flock(file_, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    ~SaveLock() {
#ifdef _WIN32
        if (held_) ReleaseMutex(mutex_);
        if (mutex_) CloseHandle(mutex_);
#else
        if (file_ >= 0) ::close(file_);
#endif
    }
    SaveLock(const SaveLock &) = delete;
    SaveLock &operator=(const SaveLock &) = delete;
    bool Held() const { return held_; }

  private:
#ifdef _WIN32
    HANDLE mutex_ = nullptr;
#else
    int file_ = -1;
#endif
    bool held_ = false;
};

std::tm Now() {
    const std::time_t t = std::time(nullptr);
    std::tm now{};
#ifdef _WIN32
    localtime_s(&now, &t);
#else
    localtime_r(&t, &now);
#endif
    return now;
}

} // namespace

std::string SmashSaveProblem(const Bytes &d) {
    if (d.size() != kSize || U32(d, 0) != kSize || U32(d, 4) != kFormat) return "it is not a save of 13.0.5's layout";
    if (U32(d, 8) != kVersion1305) return "another version of the game wrote it last";
    for (size_t f = 0; f < kFighters; ++f) {
        const size_t at = kFlags + 8 * f;
        if (d[at] > 1 || d[at + 5] || d[at + 6] || d[at + 7]) return "its fighters are not as expected";
    }
    if (std::any_of(kStarters.begin(), kStarters.end(), [&](size_t f) { return d[kFlags + 8 * f] != 1; })) return "one of its first fighters is locked";
    std::vector<size_t> milestones = FighterMilestones();
    milestones.insert(milestones.end(), kBoardMilestones.begin(), kBoardMilestones.end());
    for (const size_t m : milestones)
        if (const uint64_t r = U64(d, kMilestones + 8 * m); r && !(r >> 63)) return "its milestones are not as expected";
    return {};
}

int UnlockSmashSave(Bytes &d, SmashUnlock what, const std::tm &now) {
    if (!SmashSaveProblem(d).empty()) return 0;
    int n = UnlockFighters(d) + MarkMilestones(d, FighterMilestones(), MilestoneRecord(now, 4)) + RepairOldRecord(d);
    if (what == SmashUnlock::Fighters) return n;
    n += MarkMilestones(d, kBoardMilestones, MilestoneRecord(now, 2));
    for (size_t c = 0; c < kChallengeCount; ++c)
        for (const size_t bit : {3 * c, 3 * c + 1}) // cleared, and its panel shown
            n += SetBits(d, kChallenges + bit / 8, static_cast<uint8_t>(1u << (bit % 8)));
    for (const Mask &mask : kMasks) n += SetMask(d, mask);
    return n;
}

std::string UnlockSmashInstall(const fs::path &install) {
    const bool everything = SettingOn(install, "complete_save.txt");
    if (!everything && !SettingOn(install, "unlock_fighters.txt")) return {};
    const fs::path dir = install / "save" / kUser, file = dir / "save_data" / "system_data.bin";
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return {};
    const std::string left = "the save was left as it is: ";
    if (MainBuildId(install) != kBuildId1305) return left + "the game built here is not 13.0.5";
    if (GameRuns(install)) return left + "the game is running";
    const SaveLock lock(dir);
    if (!lock.Held()) return left + "something else is writing it";
    fs::path unfinished = dir;
    unfinished += ".commit";
    if (fs::exists(unfinished, ec)) return left + "the game has still to finish writing it";
    auto save = ReadAll(file);
    if (!save) return left + "it could not be read";
    if (const std::string problem = SmashSaveProblem(*save); !problem.empty()) return left + problem;
    const Bytes before = *save;
    const std::tm now = Now();
    const int changed = UnlockSmashSave(*save, everything ? SmashUnlock::Everything : SmashUnlock::Fighters, now);
    if (!changed) return {};

    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", &now);
    const fs::path backups = install / "save_backups";
    const std::string name = std::string("system_data.bin.before-") + (everything ? "complete-" : "unlock-") + stamp;
    fs::create_directories(backups, ec);
    fs::path backup = backups / name;
    for (int i = 2; fs::exists(backup, ec); ++i) backup = backups / (name + "-" + std::to_string(i));
    if (!WriteAll(backup, before) || ReadAll(backup) != before) return left + "no copy of it could be made";
    fs::path fresh = file;
    fresh += ".complete.tmp";
    if (!WriteAll(fresh, *save) || ReadAll(fresh) != *save) {
        fs::remove(fresh, ec);
        return left + "the new one could not be written";
    }
    fs::rename(fresh, file, ec);
    if (ec) {
        const std::string why = ec.message();
        fs::remove(fresh, ec);
        return left + why;
    }
    return std::string(everything ? "everything" : "the fighters") + " unlocked in the save (" + std::to_string(changed) + " changes; before: " +
           platform::ToUtf8(backup) + ")";
}

void OpenSmashStart::BeforeStart(const InstallFacts &facts) {
    if (const std::string done = UnlockSmashInstall(facts.install); !done.empty()) log::Info("play: {}: {}", facts.game->Id(), done);
}

bool OpenSmashStart::Applies(const InstallFacts &, const LaunchContext &, std::string *why) const {
    *why = "Infinity has no server for it yet";
    return false;
}

std::optional<AdapterStart> OpenSmashStart::Prepare(const InstallFacts &, const LaunchContext &, const AdapterProgress &, std::string *error) {
    if (error) *error = "Infinity has no server for it yet";
    return std::nullopt;
}

} // namespace infinity::core::games
