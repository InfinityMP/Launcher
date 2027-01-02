// MK8-online's "Play on Infinity" from the launcher's Play: see Mk8Online.h for what it replicates and where from
// (MK8-online, https://github.com/Vnnc1/MK8-online, GPL-3.0-or-later).
#include "core/games/adapters/Mk8Online.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#endif

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;
using json::Bool;
using json::Get;
using json::Num;
using json::Str;

namespace {

std::string ReadText(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    return text.str();
}

struct Doc {
    explicit Doc(const std::string &text) : doc(yyjson_read(text.data(), text.size(), 0)) {}
    ~Doc() { yyjson_doc_free(doc); }
    Doc(const Doc &) = delete;
    Doc &operator=(const Doc &) = delete;
    yyjson_val *Root() const { return doc ? yyjson_doc_get_root(doc) : nullptr; }
    yyjson_doc *doc;
};

// A build record MK8-online plays (server.rs installation / candidate): its text when it is one.
std::string BuildRecord(const fs::path &file, const char *profile, bool verified) {
    std::string text = ReadText(file);
    const Doc doc(text);
    yyjson_val *r = doc.Root();
    if (!yyjson_is_obj(r) || Num(r, "schema") != 2 || Str(r, "profile") != profile || Bool(r, "gameplay_verified") != verified) return {};
    return text;
}

// The Mii's name as mii.rs Appearance::validate takes it: 1 to 10 characters, none a control one.
bool UsableMiiName(const std::string &name) {
    size_t characters = 0;
    for (const char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c & 0xC0) != 0x80) ++characters;
        if (c < 0x20 || c == 0x7F) return false;
    }
    return characters >= 1 && characters <= 10 && name.find_first_not_of(' ') != std::string::npos;
}

// seat.rs public: not this computer, nor the player's own network (nor carrier-grade NAT, link-local, multicast...).
bool PublicIpv4(const std::array<int, 4> &ip) {
    const int a = ip[0], b = ip[1];
    const bool is_private = a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
    const bool shared = a == 100 && b >= 64 && b < 128;
    const bool broadcast = ip == std::array<int, 4>{255, 255, 255, 255};
    return !(is_private || a == 127 || (a == 169 && b == 254) || a == 0 || broadcast || (a >= 224 && a < 240) || shared);
}

std::optional<std::array<int, 4>> ParseIpv4(const std::string &text) {
    std::array<int, 4> ip{};
    int part = 0;
    size_t i = 0;
    for (; part < 4; ++part) {
        size_t start = i;
        int value = 0;
        while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) && i - start < 3) value = value * 10 + (text[i++] - '0');
        if (i == start || value > 255) return std::nullopt;
        ip[static_cast<size_t>(part)] = value;
        if (part < 3) {
            if (i >= text.size() || text[i] != '.') return std::nullopt;
            ++i;
        }
    }
    if (i != text.size()) return std::nullopt;
    return ip;
}

std::optional<std::string> SystemIpv4(const std::string &host) {
#ifdef _WIN32
    static const bool ready = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    if (!ready) return std::nullopt;
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *found = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 || !found) return std::nullopt;
    char text[INET_ADDRSTRLEN] = {};
    const auto *in = reinterpret_cast<const sockaddr_in *>(found->ai_addr);
    const bool ok = inet_ntop(AF_INET, &in->sin_addr, text, sizeof text) != nullptr;
    freeaddrinfo(found);
    return ok ? std::optional<std::string>(text) : std::nullopt;
}

// The folder of base holding this program's unpacked sources: each version unpacks to <base>/<16 characters of its
// payload's id> (main.rs unpack_payload), and the program carries that id, so the folder it names is its own. A
// program that names none (an AppImage keeps it compressed) takes the newest.
fs::path SourcesOf(const fs::path &base, const fs::path &program) {
    std::error_code ec;
    std::vector<std::pair<fs::path, fs::file_time_type>> found;
    for (const auto &entry : fs::directory_iterator(base, ec)) {
        if (!entry.is_directory(ec) || entry.path().filename().string().size() != 16) continue;
        if (!fs::is_regular_file(entry.path() / "toolchain" / "settings_layout.py", ec)) continue;
        found.emplace_back(entry.path(), entry.last_write_time(ec));
    }
    if (found.empty()) return {};
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    if (found.size() > 1) {
        const std::string bytes = ReadText(program);
        for (const auto &[dir, time] : found)
            if (bytes.find(dir.filename().string()) != std::string::npos) return dir;
    }
    return found.front().first;
}

std::string MenuLanguage(std::string code) {
    // language.rs: the languages its pages and the game's menu have
    std::transform(code.begin(), code.end(), code.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (code.rfind("pt", 0) == 0) return "pt-BR";
    if (code.rfind("es", 0) == 0) return "es";
    return "en";
}

} // namespace

Mk8Data ReadMk8Data(const fs::path &local, const std::string &gamertag) {
    Mk8Data data;
    data.install_json = BuildRecord(local / "active.json", "mk8d-smm2-qualified", true);
    if (data.install_json.empty()) {
        data.install_json = BuildRecord(local / "candidate.json", "mk8d-smm2-experimental", false);
        data.candidate = !data.install_json.empty();
    }
    if (data.install_json.empty()) {
        data.refusal = "no-build";
        return data;
    }
    {
        const Doc build(data.install_json);
        if (!Bool(build.Root(), "infinity_supported")) data.refusal = "build-without-infinity";
    }
    const Doc mii(ReadText(local / "mii-profile.json"));
    yyjson_val *profile = mii.Root();
    data.mii_name = Str(Get(profile, "appearance"), "name");
    std::error_code ec;
    if (const std::string name = gamertag.substr(0, 10); !fs::exists(local / "mii-profile.json", ec) && UsableMiiName(name)) {
        data.mii_name = name; // gamertags are plain ASCII: a cut is a whole character
        data.new_mii = true;
    } else if (!yyjson_is_obj(profile) || Num(profile, "schema") != 1 || !UsableMiiName(data.mii_name)) {
        data.mii_name.clear();
        if (data.refusal.empty()) data.refusal = "no-mii";
        return data;
    }
    // ctgp.rs enabled: the CTGP pack plays offline
    const Doc ctgp(ReadText(local / "ctgp.json"));
    if (Bool(ctgp.Root(), "enabled") && data.refusal.empty()) data.refusal = "ctgp";
    // mii_native.rs launch_directory(.., online): the converted head stays offline
    std::string id;
    if (yyjson_val *bytes = Get(profile, "id"); yyjson_is_arr(bytes)) {
        size_t i = 0, n = 0;
        yyjson_val *b = nullptr;
        yyjson_arr_foreach(bytes, i, n, b) {
            static const char *hex = "0123456789abcdef";
            const int v = static_cast<int>(yyjson_get_num(b)) & 0xFF;
            id += hex[v >> 4], id += hex[v & 15];
        }
    }
    const Doc head(ReadText(local / "profiles" / id / "native-head.json"));
    if (!id.empty() && Bool(head.Root(), "enabled") && data.refusal.empty()) data.refusal = "mii-head";
    return data;
}

bool WriteMk8Mii(const fs::path &local, const std::string &name) {
    const fs::path file = local / "mii-profile.json";
    std::error_code ec;
    if (fs::exists(file, ec) || !UsableMiiName(name)) return false;
    std::random_device random;
    std::array<int, 16> id{};
    for (int &b : id) b = static_cast<int>(random() & 0xFF);
    id[6] = (id[6] & 0x0F) | 0x40; // a version 4 UUID, as mii.rs makes it
    id[8] = (id[8] & 0x3F) | 0x80;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *r = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, r);
    yyjson_mut_obj_add_int(doc, r, "schema", 1);
    yyjson_mut_val *bytes = yyjson_mut_arr(doc);
    for (const int b : id) yyjson_mut_arr_add_int(doc, bytes, b);
    yyjson_mut_obj_add_val(doc, r, "id", bytes);
    yyjson_mut_val *appearance = yyjson_mut_obj(doc); // its face left out: MK8-online's default
    yyjson_mut_obj_add_strcpy(doc, appearance, "name", name.c_str());
    yyjson_mut_obj_add_int(doc, appearance, "color", 0);
    yyjson_mut_obj_add_int(doc, appearance, "gender", 0);
    yyjson_mut_obj_add_val(doc, r, "appearance", appearance);
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, nullptr);
    const std::string out = text ? text : "";
    std::free(text);
    yyjson_mut_doc_free(doc);
    const fs::path temp = local / "mii-profile.json.infinity-new";
    {
        std::ofstream to(temp, std::ios::binary | std::ios::trunc);
        if (out.empty() || !(to << out) || !to.flush()) return false;
    }
    fs::rename(temp, file, ec);
    return !ec;
}

fs::path FindMk8Root(const fs::path &program) {
    std::error_code ec;
    const fs::path dir = program.parent_path();
    if (program.extension() == ".exe") {
        // main.rs project_root: a portable copy's home, else the setup's, else LOCALAPPDATA's
        fs::path base;
        if (fs::exists(dir / "portable.txt", ec)) base = dir / "portable";
        else if (const Doc setup(ReadText(dir / "mk8-online.json")); !Str(setup.Root(), "home").empty())
            base = platform::FromUtf8(Str(setup.Root(), "home"));
        else if (const fs::path appdata = platform::EnvPath("LOCALAPPDATA"); !appdata.empty()) base = appdata / "MK8-online";
        return base.empty() ? fs::path() : SourcesOf(base, program);
    }
    // installer_linux.rs project_root: $XDG_DATA_HOME (or ~/.local/share)/MK8-online/versions/<id>
    fs::path share = platform::EnvPath("XDG_DATA_HOME");
    if (!share.is_absolute()) share = platform::EnvPath("HOME") / ".local" / "share";
    return SourcesOf(share / "MK8-online" / "versions", program);
}

std::optional<std::string> Mk8GameServer(const std::string &lobby, bool local,
                                         const std::function<std::optional<std::string>(const std::string &host)> &ipv4) {
    const size_t colon = lobby.rfind(':');
    if (colon == std::string::npos || colon == 0) return std::nullopt;
    const std::string host = lobby.substr(0, colon), port_text = lobby.substr(colon + 1);
    if (port_text.empty() || port_text.size() > 5 || !std::all_of(port_text.begin(), port_text.end(), [](unsigned char c) { return std::isdigit(c); }))
        return std::nullopt;
    const int port = std::atoi(port_text.c_str());
    if (port < 1 || port > 65532) return std::nullopt; // its NAT check is on the three ports after it
    std::optional<std::string> address = ParseIpv4(host) ? std::optional<std::string>(host) : ipv4(host);
    if (!address) return std::nullopt;
    const auto ip = ParseIpv4(*address);
    if (!ip || (!local && !PublicIpv4(*ip))) return std::nullopt;
    return *address + ":" + port_text;
}

bool Mk8TicketUsable(const std::string &ticket) {
    return !ticket.empty() && ticket.size() < 400 &&
           std::all_of(ticket.begin(), ticket.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
}

std::string Mk8SupervisorRequest(const fs::path &root, const fs::path &local, const Mk8Data &data, const std::string &language,
                                 const online::HeldSeat &seat, const std::string &player, const std::string &address, const std::string &host) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *r = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, r);
    auto str = [&](yyjson_mut_val *obj, const char *key, const std::string &value) { yyjson_mut_obj_add_strcpy(doc, obj, key, value.c_str()); };
    str(r, "root", platform::ToUtf8(root));
    str(r, "local", platform::ToUtf8(local));
    str(r, "browser_language", MenuLanguage(language));
    const Doc install(data.install_json);
    yyjson_mut_obj_add_val(doc, r, "install", yyjson_val_mut_copy(doc, install.Root()));
    yyjson_mut_obj_add_null(doc, r, "network");
    str(r, "username", data.mii_name);
    yyjson_mut_obj_add_bool(doc, r, "candidate", data.candidate);
    yyjson_mut_obj_add_null(doc, r, "launcher_pid");
    yyjson_mut_obj_add_null(doc, r, "auto_lan");
    yyjson_mut_obj_add_bool(doc, r, "two_player_guest", false);
    yyjson_mut_obj_add_bool(doc, r, "skip_romfs_mods", false);
    // seat.rs Seat, as it crosses into the supervisor
    yyjson_mut_val *s = yyjson_mut_obj(doc);
    str(s, "server", seat.server);
    str(s, "player", player); // from 0.10.0 it must be there, and be the account signed in; one before passes over it
    str(s, "id", seat.view.id);
    str(s, "key", seat.view.key);
    str(s, "ticket", seat.view.ticket);
    yyjson_mut_obj_add_uint(doc, s, "position", static_cast<uint64_t>(std::max(seat.view.position, 0)));
    yyjson_mut_obj_add_uint(doc, s, "wait_ms", static_cast<uint64_t>(std::max(seat.view.next_poll_ms, 0)));
    str(s, "address", address);
    str(s, "name", host);
    str(s, "certificates", seat.lobby.certificate);
    yyjson_mut_obj_add_val(doc, r, "infinity", s);
    yyjson_mut_obj_add_null(doc, r, "rustendo");
    size_t len = 0;
    char *text = yyjson_mut_write(doc, 0, &len);
    std::string out = text ? std::string(text, len) : std::string();
    std::free(text);
    yyjson_mut_doc_free(doc);
    return out;
}

bool Mk8OnlineStart::Applies(const InstallFacts &facts, const LaunchContext &context, std::string *why) const {
    auto no = [&](const char *reason) {
        if (why) *why = reason;
        return false;
    };
    if (context.front_end) return no("its own launcher was asked for");
    if (!context.with_mod) return no("offline");
    const std::string gamertag = gamertag_();
    if (gamertag.empty()) return no("not signed in");
    const fs::path program = facts.Program();
#ifndef _WIN32
    if (program.extension() == ".exe") return no("the Windows build (through Proton)");
#endif
    const Mk8Data data = ReadMk8Data(facts.Places().Path("{data}"), gamertag);
    if (!data.refusal.empty()) return no(data.refusal.c_str()); // MK8-online's own start says what is missing
    if (FindMk8Root(program).empty()) return no("its sources are not unpacked");
    return true;
}

std::optional<AdapterStart> Mk8OnlineStart::Prepare(const InstallFacts &facts, const LaunchContext &context,
                                                    const AdapterProgress &progress, std::string *error) {
    auto fail = [&](std::string code) -> std::optional<AdapterStart> {
        if (error) *error = std::move(code);
        return std::nullopt;
    };
    const fs::path local = facts.Places().Path("{data}");
    const std::string player = gamertag_();
    const Mk8Data data = ReadMk8Data(local, player);
    const fs::path root = FindMk8Root(facts.Program());
    if (!data.refusal.empty() || root.empty()) return fail(data.refusal.empty() ? "no-sources" : data.refusal);
    if (data.new_mii) {
        if (!WriteMk8Mii(local, data.mii_name)) return fail("no-mii");
        log::Info("mk8: a first Mii made, named {}", data.mii_name);
    }
    // the server the player chose, or the automatic one once the directory has answered
    std::string server;
    for (int tries = 0; tries < 50 && server.empty() && !progress.cancelled; ++tries) {
        server = choice_.For(facts.game->infinity).server;
        if (server.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (progress.cancelled) return fail("CANCELLED");
    if (server.empty()) return fail("SERVER_OFFLINE");

    std::string code;
    auto seat = seats_.Take(server, progress.in_line, progress.cancelled, &code);
    if (!seat) return fail(code);
    const bool on_this_computer = server.rfind("http://127.0.0.1:", 0) == 0;
    const auto address = Mk8GameServer(seat->lobby.address, on_this_computer, SystemIpv4);
    if (!address || !Mk8TicketUsable(seat->view.ticket)) {
        seats_.Leave(*seat);
        return fail("SERVER_OFFLINE");
    }
    const std::string host = seat->lobby.address.substr(0, seat->lobby.address.rfind(':'));

    LaunchContext own = context;
    own.front_end = true; // its program, environment and folder, with the supervisor's argument alone
    std::string why;
    auto spec = BuildStartCommand(facts, own, &why);
    if (!spec) {
        seats_.Leave(*seat);
        return fail(why);
    }
    spec->args = {"--game-supervisor"};
    spec->input = Mk8SupervisorRequest(root, local, data, language_(), *seat, player, *address, host) + "\n";
    spec->capture_output = true;
    spec->new_console = true;
    spec->outlives_launcher = true; // the game plays on when the launcher closes, its seat kept by the supervisor
    log::Info("mk8: seated on {}, game server {}", server, *address);

    AdapterStart start;
    start.spec = std::move(*spec);
    start.started = [](const std::string &line) { return line.rfind("READY ", 0) == 0; };
    start.abandon = [this, held = *seat] { seats_.Leave(held); };
    return start;
}

} // namespace infinity::core::games
