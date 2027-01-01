#include "core/games/GameSettings.h"
#include "core/games/adapters/OpenSmash.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <memory>
#include <string_view>
#include <system_error>

#include "core/games/GameCommands.h"
#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/online/Endpoints.h"
#include "core/platform/Paths.h"

extern "C" {
#include "plat_http.h"
}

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

// ---- the network

namespace {

const ManifestSetting *NetworkSetting(const InstallFacts &facts) {
    if (!facts.game) return nullptr;
    const auto &settings = facts.Manifest().settings;
    const auto it = std::find_if(settings.begin(), settings.end(), [](const ManifestSetting &s) { return s.id == "online_network"; });
    return it == settings.end() ? nullptr : &*it;
}

// The choice that sets word; -1 none.
int NetworkChoice(const ManifestSetting &setting, const std::string &word) {
    for (size_t i = 0; i < setting.choices.size(); ++i)
        if (const auto it = setting.choices[i].set.find("online_network"); it != setting.choices[i].set.end() && it->second == word) return static_cast<int>(i);
    return -1;
}

} // namespace

std::vector<PlayPlace> OpenSmashStart::Places(const InstallFacts &facts) const {
    std::vector<PlayPlace> places;
    const ManifestSetting *setting = NetworkSetting(facts);
    if (!setting) return places;
    const SmashNetwork now = SmashNetworkOf(facts.install);
    if (NetworkChoice(*setting, "opensmash") >= 0) places.push_back({"opensmash", "OpenSmash", now == SmashNetwork::OpenSmash});
    if (NetworkChoice(*setting, "offline") >= 0) places.push_back({"offline", "", now == SmashNetwork::Offline});
    return places;
}

bool OpenSmashStart::PlayAt(const InstallFacts &facts, const std::string &place) const {
    const ManifestSetting *setting = NetworkSetting(facts);
    const int choice = setting ? NetworkChoice(*setting, place.empty() ? "infinity" : place) : -1;
    std::string error = "this version of the game has no such choice";
    if (choice >= 0) {
        auto settings = GameSettings::Load(facts, &error);
        if (settings) {
            settings->Choose(setting->id, choice);
            if (settings->Save(&error)) return true;
        }
    }
    log::Warning("opensmash: the network was not changed: {}", error);
    return false;
}

// ---- online play on SmashMP

bool SmashTicketFits(const std::string &ticket) {
    // the game's buffer is 320 bytes; "<account>|<name>|<expiry>[|issued].<signature>", printable ASCII (a name may have a space)
    if (ticket.empty() || ticket.size() >= 320) return false;
    if (!std::all_of(ticket.begin(), ticket.end(), [](char c) { return c >= 0x20 && c <= 0x7e; })) return false;
    const size_t a = ticket.find('|'), b = a == std::string::npos ? a : ticket.find('|', a + 1);
    if (b == std::string::npos || b == a + 1 || ticket.find('.', b) == std::string::npos) return false;
    return ticket.front() != ' ' && ticket.back() != ' '; // the game trims them
}

std::optional<std::string> SmashTicketFrom(const std::string &body) {
    const json::Doc doc(body);
    const std::string ticket = json::Str(doc.Root(), "ticket");
    return SmashTicketFits(ticket) ? std::optional(ticket) : std::nullopt;
}

std::chrono::milliseconds OpenSmashRenewal(const std::string &ticket) {
    // "...|<expiry>[|<issued>...].<signature>", in seconds
    const std::string said = ticket.substr(0, ticket.rfind('.'));
    std::array<int64_t, 2> times{};
    size_t at = said.find('|', said.find('|') + 1);
    for (int64_t &time : times) {
        if (at == std::string::npos) break;
        std::from_chars(said.data() + at + 1, said.data() + said.size(), time);
        at = said.find('|', at + 1);
    }
    const int64_t from = times[1] > 0 ? times[1] : static_cast<int64_t>(std::time(nullptr)); // its own, whatever this computer's clock says
    return std::chrono::seconds(std::clamp<int64_t>((times[0] - from) / 2, 2 * 60, 30 * 60));
}

bool WriteSmashTicket(const fs::path &file, const std::string &ticket) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path fresh = file;
    fresh += ".tmp";
    if (!WriteAll(fresh, Bytes(ticket.begin(), ticket.end()))) {
        fs::remove(fresh, ec);
        return false;
    }
#ifndef _WIN32
    fs::permissions(fresh, fs::perms::owner_read | fs::perms::owner_write, ec); // the player's alone
#endif
    fs::rename(fresh, file, ec);
    if (ec) fs::remove(fresh, ec);
    return !ec;
}

std::optional<SmashServer> SmashServerFrom(const OnlineEndpoints &to) {
    if (to.lobby_port < 1 || to.lobby_port > 65535) return std::nullopt;
    const std::string origin = online::NormalizeServiceUrl(to.server);
    const size_t scheme = origin.find("://");
    if (scheme == std::string::npos) return std::nullopt;
    const std::string rest = origin.substr(scheme + 3), host = rest.substr(0, rest.find(':'));
    const auto plain = [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-'; };
    if (host.empty() || host.size() > 253 || !std::all_of(host.begin(), host.end(), plain)) return std::nullopt;
    if (origin.substr(0, scheme) != "https" && host != "127.0.0.1" && host != "localhost") return std::nullopt;
    const std::string theirs = online::NormalizeServiceUrl(to.identity), ours = online::NormalizeServiceUrl(to.player_identity);
    if (theirs.empty() || (theirs != ours && !(online::GamesKnowIdentity(theirs) && online::GamesKnowIdentity(ours)))) return std::nullopt;
    return SmashServer{origin, host + ":" + std::to_string(to.lobby_port)};
}

void AddSmashOnline(system::ProcessSpec &spec, const SmashServer &server, const fs::path &file) {
    spec.env["SSBU_ONLINE_TICKET_FILE"] = platform::ToUtf8(file);
    spec.env["SSBU_OFFICIAL_LOBBY"] = server.lobby;
    spec.env["SSBU_NET_RELAY"] = server.lobby;
}

void AddOpenSmashOnline(system::ProcessSpec &spec, const fs::path &file) {
    spec.env["SSBU_ONLINE_TICKET_FILE"] = platform::ToUtf8(file);
    spec.env["SSBU_NET_RELAY"] = "auto"; // the game's own choice of a region, and online_server.txt's code for it
    spec.env.erase("SSBU_OFFICIAL_LOBBY");
}

void AddSmashOffline(system::ProcessSpec &spec) {
    spec.env["SSBU_NET_RELAY"] = "off";
    spec.env.erase("SSBU_OFFICIAL_LOBBY"), spec.env.erase("SSBU_ONLINE_TICKET_FILE");
}

fs::path SmashTicketFile(const fs::path &install) { return install / "config" / "infinity.ticket"; }
fs::path OpenSmashTicketFile(const fs::path &install) { return install / "build" / "cache" / "online_pass.txt"; }

SmashAnswer PostSmashTicket(const std::string &origin, const std::string &token) {
    const std::string url = origin + "/signin/v1/ticket";
    std::string body(16 * 1024, '\0');
    PlatHttpRequest q{};
    q.method = "POST";
    q.url = url.c_str();
    q.bearer = token.c_str();
    q.accept = "application/json";
    q.timeout_ms = 10000;
    q.no_redirect = 1; // the token goes to that server only
    const PlatHttpResult r = plat_http_ex(&q, body.data(), body.size());
    body.resize(r.length);
    return {r.status, std::move(body)};
}

std::optional<std::string> OpenSmashStart::Ticket(const std::string &origin, const std::atomic<bool> *cancelled) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto token = tokens_.IdentityToken(origin);
        // signed in, the session's token still on its way (the launcher just started): wait for it a little
        for (int wait = 0; cancelled && !token.status.Ok() && token.status.code == "NOT_SIGNED_IN" && wait < 40 && !*cancelled; ++wait) {
            if (player_().empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            token = tokens_.IdentityToken(origin);
        }
        if (!token.status.Ok()) {
            if (token.status.code != "NOT_SIGNED_IN") log::Info("opensmash: no identity token ({} {})", token.status.status, token.status.code);
            return std::nullopt;
        }
        const SmashAnswer answer = post_(origin, token.value);
        if (answer.status == 401 && attempt == 0) continue; // the token ended early: a new one, once
        if (answer.status == 200) {
            if (auto ticket = SmashTicketFrom(answer.body)) return ticket;
            log::Warning("opensmash: SmashMP's ticket is not one the game takes");
            return std::nullopt;
        }
        const json::Doc doc(answer.body);
        log::Info("opensmash: no ticket from SmashMP ({} {})", answer.status, json::Str(doc.Root(), "error"));
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<SmashRenewal> OpenSmashStart::Renewal(const std::string &origin) {
    auto ticket = Ticket(origin);
    return ticket ? std::optional(SmashRenewal{std::move(*ticket), renew_}) : std::nullopt;
}

void OpenSmashStart::KeepFresh(SmashRenewals renewals, std::chrono::milliseconds first, fs::path file, std::function<bool()> running) {
    using Clock = std::chrono::steady_clock;
    std::unique_lock lock(mutex_);
    const uint64_t mine = generation_;
    auto due = Clock::now() + first; // the next ticket
    for (;;) {
        // closing (no window left): the game is looked at every few seconds, so the launcher ends soon after it
        const auto look = closing_ ? std::min<Clock::time_point>(due, Clock::now() + look_) : due;
        const bool was_closing = closing_;
        wake_.wait_until(lock, look, [&] { return generation_ != mine || closing_ != was_closing; });
        if (generation_ != mine) return;
        lock.unlock();
        if (!running()) {
            log::Info("opensmash: the game ended: its ticket is no longer renewed");
            return;
        }
        if (Clock::now() >= due) {
            const auto renewal = renewals();
            const bool written = renewal && WriteSmashTicket(file, renewal->ticket);
            if (!written) log::Info("opensmash: the ticket was not renewed: again in {} s", retry_.count() / 1000);
            due = Clock::now() + (written ? renewal->next : retry_);
        }
        lock.lock();
    }
}

void OpenSmashStart::Close() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
    }
    wake_.notify_all();
    if (renewer_.joinable()) {
        log::Info("opensmash: the launcher closes: the game's ticket is renewed until the game ends");
        renewer_.join();
    }
}
OpenSmashStart::~OpenSmashStart() {
    // (the window is gone by now) a game that plays on keeps its ticket: the launcher's process ends once the game does,
    // so its wins still count and it can join the lobby again
    Close();
}

bool OpenSmashStart::Applies(const InstallFacts &, const LaunchContext &context, std::string *why) const {
    auto no = [&](const char *reason) {
        if (why) *why = reason;
        return false;
    };
    if (context.front_end) return no("its own launcher was asked for");
    if (!context.with_mod) return no("offline");
    return true;
}

void OpenSmashStart::StartRenewing(SmashRenewals renewals, std::chrono::milliseconds first, fs::path file, fs::path install) {
    {
        const std::lock_guard lock(mutex_);
        ++generation_; // the renewer of an earlier start ends
    }
    wake_.notify_all();
    if (renewer_.joinable()) renewer_.join();
    renewer_ = std::thread([this, renewals = std::move(renewals), first, file = std::move(file), install = std::move(install)] {
        KeepFresh(renewals, first, file, [install] { return GameRuns(install); });
    });
}

std::optional<OfflineStart> OpenSmashStart::ToInfinity(system::ProcessSpec &spec, const InstallFacts &facts, const std::atomic<bool> &cancelled) {
    if (player_().empty()) return OfflineStart{"Infinity", OfflineStart::Why::SignedOut};
    const fs::path file = SmashTicketFile(facts.install);
    // the Beholder's list comes a moment after the launcher starts: waited for a little, once there was none yet
    std::optional<SmashServer> server;
    for (int tries = 0; tries < 25 && !cancelled; ++tries) {
        const OnlineEndpoints to = choice_.For(facts.game->infinity);
        if ((server = SmashServerFrom(to)) || to.listed) break; // listed, and still not one to play on: waiting changes nothing
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (!server) log::Info("opensmash: no server of the Beholder's list to play on");
    const auto ticket = server ? Ticket(server->origin, &cancelled) : std::nullopt;
    if (!ticket || cancelled || !WriteSmashTicket(file, *ticket)) return OfflineStart{"Infinity", OfflineStart::Why::NoAnswer};
    AddSmashOnline(spec, *server, file);
    StartRenewing([this, origin = server->origin] { return Renewal(origin); }, renew_, file, facts.install);
    log::Info("opensmash: signed in to {}, the game starts online", server->origin);
    return std::nullopt;
}

std::optional<OfflineStart> OpenSmashStart::ToOpenSmash(system::ProcessSpec &spec, const InstallFacts &facts) {
    AddSmashOffline(spec); // without a ticket its lobby takes nobody
    const fs::path file = OpenSmashTicketFile(facts.install);
    const OpenSmashAccount::Ticket ticket = account_ ? account_->NewTicket() : OpenSmashAccount::Ticket{{}, true};
    if (ticket.signed_out) {
        std::error_code ec;
        fs::remove(file, ec); // the one from before is no longer the player's to use
    }
    if (ticket.text.empty() || !WriteSmashTicket(file, ticket.text))
        return OfflineStart{"OpenSmash", ticket.signed_out ? OfflineStart::Why::SignedOut : OfflineStart::Why::NoAnswer};
    AddOpenSmashOnline(spec, file);
    const SmashRenewals renewals = [this]() -> std::optional<SmashRenewal> {
        OpenSmashAccount::Ticket next = account_->NewTicket();
        if (next.text.empty()) return std::nullopt;
        const auto until = OpenSmashRenewal(next.text);
        return SmashRenewal{std::move(next.text), until};
    };
    StartRenewing(renewals, OpenSmashRenewal(ticket.text), file, facts.install);
    log::Info("opensmash: signed in to OpenSmash, the game starts online on its servers");
    return std::nullopt;
}

std::optional<AdapterStart> OpenSmashStart::Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &progress,
                                                    std::string *error) {
    std::string why;
    auto spec = BuildStartCommand(facts, context, &why);
    if (!spec) {
        if (error) *error = why;
        return std::nullopt;
    }
    AdapterStart start;
    switch (SmashNetworkOf(facts.install)) {
    case SmashNetwork::Infinity: start.offline = ToInfinity(*spec, facts, progress.cancelled); break;
    case SmashNetwork::OpenSmash: start.offline = ToOpenSmash(*spec, facts); break;
    case SmashNetwork::Offline: AddSmashOffline(*spec); break; // as the player chose
    }
    if (progress.cancelled) {
        if (error) *error = "CANCELLED";
        return std::nullopt;
    }
    if (start.offline) log::Info("opensmash: no ticket from {}, the game starts offline", start.offline->service);
    start.spec = std::move(*spec); // no ready line to wait for: it is through once it runs
    return start;
}

} // namespace infinity::core::games
