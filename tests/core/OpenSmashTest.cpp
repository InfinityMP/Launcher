// Super Smash Bros. Ultimate: what its recipe needs of the launcher (a license to accept, the folder the game starts in, a
// file that holds one word, a .cmd for a setup) and OpenSmash's complete save.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <iterator>
#include <string>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/GameService.h"
#include "core/games/GameSettings.h"
#include "core/games/InstallInspector.h"
#include "core/games/adapters/OpenSmash.h"
#include "core/platform/Paths.h"
#include "core/system/Download.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/system/Sha256.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

fs::path Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
    return file;
}

std::string Text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

const char *kManifest = R"({"format":1,"name":"S","repo":"a/s",
    "inputs":[{"id":"game","label":"x","formats":[{"type":"folder"}]}],
    "prepare":{"program":["prepare.cmd"],"args":["-Game","{input:game}"],"done":["{install}/build/s.exe"],"options":[
        {"id":"sdk","label":"The SDK","args":["-AcceptLicense"],"license":{"name":"Terms","url":"https://example.net/1"},"required":true},
        {"id":"extra","label":"More","args":["-Extra"],"license":{"name":"Other","url":"https://example.net/2"}},
        {"id":"plain","label":"Plain","args":["-Plain"]},
        {"id":"off","label":"Off","args":["-Off"],"default":false},
        {"id":"mac","label":"Mac","args":["-Mac"],"os":["macos"]}]},
    "start":{"program":["build/s.exe","S.exe"],"args":["dump/modules"]}})";
const char *kInfinity = R"({"id":"s","name":"S","repo":"a/s","accepted_repos":["a/s"],"start_in":"{install}","prepare_env":{"S_TAG":"v{version}"},"proof":["S.exe"],
    "front_end":{"program":["S.exe"],"env":{"S_UPDATE":"off"}},
    "packages":{"windows-x64":[{"repo":"a/s","tag":"v1","name":"s.zip","size":1,"sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","kind":"zip"}],
                "linux-x64":[{"repo":"a/s","tag":"v1","name":"s.zip","size":1,"sha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","kind":"zip"}]},
    "options":{"config":[{"id":"everything","format":"word","file":[{"path":"{install}/config/complete_save.txt"}]}],
               "groups":[{"id":"Save"}],
               "settings":[{"id":"complete_save","in":"everything","group":"Save","label":"Unlock",
                            "choices":[{"label":"Off","set":{"v":"off"}},{"label":"On","set":{"v":"on"}}],"defaults":{"v":"on"}}]}})";

class MemoryStore final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override {
        entries = list;
        return true;
    }
    std::vector<LibraryEntry> entries;
};
class NoProbe final : public system::ISystemProbe {
  public:
    system::SystemReport Scan() override { return {}; }
    std::unique_ptr<system::IRunner> MakeRunner(const system::RunnerInfo &) override { return nullptr; }
};
class NoDownloads final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};
// Keeps what it was asked to start.
class Watched final : public system::IProcessLauncher {
  public:
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler, std::string *) override {
        args = spec.args, env = spec.env;
        return nullptr;
    }
    std::vector<std::string> args;
    std::map<std::string, std::string> env;
};

// A save as the game leaves one after a while, the same bytes as the one OpenSmash's own code was given (kMade).
std::vector<uint8_t> MakeSave() {
    std::vector<uint8_t> d(0x5B4AF8);
    auto put = [&](size_t at, uint32_t v) {
        for (size_t i = 0; i < 4; ++i) d[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    uint32_t x = 12345;
    const std::pair<size_t, size_t> noise[] = {{0x20, 10}, {0x54, 12}, {0x1D0, 140}, {0x30C, 2}, {0x310, 8}, {0x328, 4}, {0x555BB8, 47}, {0x5B45DC, 140}, {0x5506A8, 17}};
    for (const auto &[at, n] : noise)
        for (size_t i = 0; i < n; ++i) x = x * 1103515245u + 12345u, d[at + i] = static_cast<uint8_t>(x >> 16);
    put(0, 0x5B4AF8), put(4, 0x1B), put(8, 0xD005);
    for (const size_t f : {0u, 1u, 2u, 3u, 5u, 6u, 7u, 8u, 20u}) d[0x53FF40 + 8 * f] = 1, d[0x53FF40 + 8 * f + 4] = static_cast<uint8_t>(f + 1);
    d[0x53FF40 + 8 * 30 + 1] = 1;
    d[0x54FED8 + 8 * 5] = 7, d[0x54FED8 + 8 * 5 + 7] = 0x80;
    d[0x54FEC8] = 9, d[0x54FEC8 + 6] = 3, d[0x54FEC8 + 7] = 0x80;
    return d;
}
std::string HashOf(const std::vector<uint8_t> &d) {
    const fs::path file = Fresh("smash-hash") / "save.bin";
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(d.data()), static_cast<std::streamsize>(d.size()));
    return system::Sha256File(file);
}
const char *kMade = "7ce49886e4cc96c9f5dcbb3131a0c4483a8a7f472de16d301f10f5cabdbe6eb3";

} // namespace

TEST_CASE("setup options: a required license stops the setup until the player accepts it, and again when it changes") {
    const fs::path root = Fresh("terms"), install = root / "s";
    Touch(install / "S.exe"), Touch(install / "prepare.cmd"), Touch(install / "recomplauncher.json", kManifest);
    const std::vector<GameFiles> files = {{kManifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    REQUIRE_MESSAGE(catalog.Errors().empty(), catalog.Errors().front());
    MemoryStore store;
    LibraryEntry e;
    e.game_id = "s", e.install = install, e.package = "s.zip", e.package_version = "1.2.0";
    store.entries.push_back(e);
    GameLibrary library(catalog, store, root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    Watched processes;
    GameService service(library, probe, downloads, processes, root / "data");
    const auto asked = [&] {
        std::string ids;
        for (const ManifestOption &o : service.TermsToAccept("s")) ids += o.id + " ";
        return ids;
    };
    CHECK(asked() == "sdk extra ");
    std::string error;
    fs::create_directories(root / "copy");
    CHECK_FALSE(service.StartSetup("s", root / "copy", {}, false, &error));
    CHECK(error == "terms");
    service.AcceptTerms("s", "plain"); // not one to accept
    CHECK(store.entries.front().accepted.empty());
    service.AcceptTerms("s", "sdk");
    CHECK(asked() == "extra ");
    REQUIRE_MESSAGE(service.StartSetup("s", root / "copy", {}, false, &error), error);
    while (service.Setup().phase == SetupSnapshot::Phase::Running) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    // the one not accepted is left out, as are the one that starts off and another system's
    CHECK(processes.args == std::vector<std::string>{"-Game", platform::ToUtf8(root / "copy"), "-AcceptLicense", "-Plain"});
    CHECK(processes.env.at("S_TAG") == "v1.2.0"); // the version installed, not the one the recipe was written for
    const auto kept = ReadLibraryJson(WriteLibraryJson(store.entries));
    REQUIRE(kept.size() == 1);
    CHECK(kept.front().accepted == std::map<std::string, std::string>{{"sdk", "https://example.net/1"}});
    // the optional parts: each starts as the recomp says, and the next setup goes by the player's choice
    const auto extras = [&] {
        std::string ids;
        for (const SetupExtra &x : service.ExtrasOf("s")) ids += x.option.id + (x.on ? "+ " : "- ");
        return ids;
    };
    CHECK(extras() == "plain+ off- ");
    service.ChooseExtra("s", "off", true), service.ChooseExtra("s", "plain", false);
    service.ChooseExtra("s", "extra", true); // that one is asked with its license
    CHECK(extras() == "plain- off+ ");
    library.Refresh(); // as the launcher started again
    CHECK(extras() == "plain- off+ ");
    service.RequestRebuild("s");
    REQUIRE_MESSAGE(service.StartSetup("s", root / "copy", {}, false, &error), error);
    while (service.Setup().phase == SetupSnapshot::Phase::Running) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(processes.args == std::vector<std::string>{"-Game", platform::ToUtf8(root / "copy"), "-AcceptLicense", "-Off"});
    CHECK(ReadLibraryJson(WriteLibraryJson(store.entries)).front().extras == std::map<std::string, bool>{{"off", true}, {"plain", false}});
    LibraryEntry old = store.entries.front();
    old.accepted["sdk"] = "https://example.net/0"; // another text was accepted
    library.Update(old);
    CHECK(asked() == "sdk extra ");
}

TEST_CASE("an install whose own manifest names no repo and no finished files starts and counts as built as ours says") {
    const std::vector<GameFiles> files = {{kManifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    const fs::path install = Fresh("no-repo");
    Touch(install / "S.exe"), Touch(install / "prepare.cmd");
    Touch(install / "recomplauncher.json", R"({"format":1,"name":"S","prepare":{"program":["prepare.cmd"],"args":["-Own"]},
        "start":{"program":["S.exe"],"args":["--play"]}})"); // as OpenSmash's
    const InstallFacts before = InspectInstall(catalog, install);
    REQUIRE(before.game);
    CHECK(before.accepted);
    CHECK_FALSE(before.set_up);
    Touch(install / "build" / "s.exe");
    const InstallFacts facts = InspectInstall(catalog, install);
    CHECK(facts.set_up);
    CHECK(facts.Manifest().prepare->args == std::vector<std::string>{"-Own"}); // how it is set up stays its own to say
    const auto start = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(start);
    CHECK(platform::FromUtf8(start->program) == install / "build" / "s.exe");
    CHECK(start->args == std::vector<std::string>{"dump/modules"});
}

TEST_CASE("prepare: a version that is not known leaves the environment the install's own manifest gives") {
    const std::vector<GameFiles> files = {{kManifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    const fs::path install = Fresh("no-version");
    Touch(install / "S.exe"), Touch(install / "prepare.cmd");
    Touch(install / "recomplauncher.json", R"({"format":1,"repo":"a/s","start":{"program":["S.exe"]},
        "prepare":{"program":["prepare.cmd"],"env":{"S_TAG":"v0.9"},"done":["{install}/build/s.exe"]}})");
    const InstallFacts facts = InspectInstall(catalog, install);
    REQUIRE(facts.game);
    const auto unknown = BuildPrepareCommand(facts, {}, {}, 0, false, nullptr);
    REQUIRE(unknown);
    CHECK(unknown->env.at("S_TAG") == "v0.9");
    const auto known = BuildPrepareCommand(facts, {}, {}, 0, false, nullptr, {{}, "1.0"});
    REQUIRE(known);
    CHECK(known->env.at("S_TAG") == "v1.0");
}

TEST_CASE("start: in the folder the recipe says; the recomp's own front end in its own, with its environment") {
    const std::vector<GameFiles> files = {{kManifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    const fs::path install = Fresh("start-in");
    Touch(install / "S.exe"), Touch(install / "build" / "s.exe"), Touch(install / "recomplauncher.json", kManifest);
    const InstallFacts facts = InspectInstall(catalog, install);
    REQUIRE(facts.game);
    const auto game = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(game);
    CHECK(fs::path(game->program).filename() == "s.exe");
    CHECK(fs::equivalent(game->cwd, install));
    CHECK_FALSE(game->env.contains("S_UPDATE"));
    LaunchContext context;
    context.front_end = true;
    const auto front = BuildStartCommand(facts, context, nullptr);
    REQUIRE(front);
    CHECK(fs::path(front->program).filename() == "S.exe");
    CHECK(front->env.at("S_UPDATE") == "off");
}

TEST_CASE("settings: a file that holds one word is a setting's value") {
    const std::vector<GameFiles> files = {{kManifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    const fs::path install = Fresh("one-word"), file = install / "config" / "complete_save.txt";
    Touch(install / "S.exe"), Touch(install / "recomplauncher.json", kManifest);
    const InstallFacts facts = InspectInstall(catalog, install);
    REQUIRE(facts.game);
    auto choice = [&] {
        const auto settings = GameSettings::Load(facts, nullptr);
        REQUIRE(settings);
        REQUIRE(settings->Views().size() == 1);
        return settings->Views().front().choice;
    };
    CHECK(choice() == 1); // no file: on
    auto settings = GameSettings::Load(facts, nullptr);
    settings->Choose("complete_save", 0);
    REQUIRE(settings->Save(nullptr));
    CHECK(Text(file) == "off\n");
    CHECK(choice() == 0);
    Touch(file, "on\r\n"); // as OpenSmash's own window writes it
    CHECK(choice() == 1);
}

#ifdef _WIN32
TEST_CASE("processes: a .cmd runs from a folder with spaces, its arguments whole") {
    const fs::path dir = Fresh("a setup & more");
    const fs::path script = Touch(dir / "prepare it.cmd", "@echo off\r\necho %2\r\necho %4\r\nexit /b 3\r\n");
    system::NativeProcessLauncher processes;
    system::ProcessSpec spec;
    spec.program = platform::ToUtf8(script);
    spec.args = {"-Game", "C:\\My games (1)\\Smash & co", "-ProdKeys", "C:\\a b\\prod.keys"};
    spec.cwd = platform::ToUtf8(dir);
    spec.capture_output = spec.new_console = true;
    std::vector<std::string> lines;
    std::string error;
    auto process = processes.Start(spec, [&](const std::string &line) { lines.push_back(line); }, &error);
    REQUIRE_MESSAGE(process, error);
    CHECK(process->Wait(10000) == 3);
    process.reset();
    CHECK(lines == std::vector<std::string>{"\"C:\\My games (1)\\Smash & co\"", "\"C:\\a b\\prod.keys\""});
}
#endif

TEST_CASE("smash: a save is unlocked byte for byte as OpenSmash does it, and a second time changes nothing") {
    std::tm now{};
    now.tm_year = 126, now.tm_mon = 11, now.tm_mday = 20, now.tm_hour = 14, now.tm_min = 30, now.tm_sec = 45;
    std::vector<uint8_t> save = MakeSave();
    REQUIRE(HashOf(save) == kMade);
    CHECK(SmashSaveProblem(save).empty());
    CHECK(UnlockSmashSave(save, SmashUnlock::Everything, now) > 0);
    CHECK(HashOf(save) == "a9584e0dfffd1f4ed093f8d4fbc2b89a8cc5b85dc88d769aeb9a6c59a2a66f13"); // CompleteSave.CompleteIn's
    CHECK(UnlockSmashSave(save, SmashUnlock::Everything, now) == 0);
    save = MakeSave();
    CHECK(UnlockSmashSave(save, SmashUnlock::Fighters, now) > 0);
    CHECK(HashOf(save) == "1ab0e1b8eba16bf0adcb47f716eab2dd07bfff40fc4675e7cb84bea6facd689e"); // and UnlockFightersIn's
    save = MakeSave(), save[8] = 4; // 13.0.4 wrote it
    const std::vector<uint8_t> other = save;
    CHECK(UnlockSmashSave(save, SmashUnlock::Everything, now) == 0);
    CHECK(save == other);
}

TEST_CASE("smash: the install's save is unlocked with a copy kept, and left alone when it must be") {
    const fs::path install = Fresh("smash-install"), user = install / "save" / "0123456789abcdeffedcba9876543210";
    const fs::path file = user / "save_data" / "system_data.bin";
    const std::vector<uint8_t> made = MakeSave();
    const std::string before(made.begin(), made.end());
    CHECK(UnlockSmashInstall(install).empty()); // no save yet: the game makes it
    Touch(file, before);
    CHECK(UnlockSmashInstall(install).find("13.0.5") != std::string::npos); // no game, or another version
    CHECK(Text(file) == before);

    std::string main(0x60, '\0');
    main.replace(0, 4, "NSO0");
    const std::string id = "\x21\x45\x0C\x64\x7B\x8C\x59\x40\xED\x5B\x68\x21\x8E\xA1\x28\xFD\x3C\x5D\x59\x7D";
    main.replace(0x40, id.size(), id);
    Touch(install / "dump" / "exefs" / "main", main);
    fs::path commit = user;
    commit += ".commit";
    Touch(commit);
    CHECK(UnlockSmashInstall(install).find("finish") != std::string::npos);
    fs::remove(commit);
    Touch(install / "config" / "complete_save.txt", "off\n"), Touch(install / "config" / "unlock_fighters.txt", "off\n");
    CHECK(UnlockSmashInstall(install).empty());
    CHECK(Text(file) == before);

    fs::remove(install / "config" / "complete_save.txt");
    CHECK(UnlockSmashInstall(install).starts_with("everything"));
    CHECK(Text(file) != before);
    std::vector<fs::path> backups;
    for (const auto &b : fs::directory_iterator(install / "save_backups")) backups.push_back(b.path());
    REQUIRE(backups.size() == 1);
    CHECK(Text(backups.front()) == before);
    CHECK(UnlockSmashInstall(install).empty()); // it has it all
    CHECK_FALSE(fs::exists(fs::path(file) += ".complete.tmp"));
}

namespace {
class SmashTokens final : public identity::IIdentityTokens {
  public:
    identity::ApiResult<std::string> IdentityToken(const std::string &aud) override {
        asked = aud;
        ++calls;
        identity::ApiResult<std::string> r;
        const bool ready = signed_in && calls > ready_after;
        r.status.status = ready ? 200 : 0;
        r.status.code = ready ? "" : "NOT_SIGNED_IN";
        r.value = "token" + std::to_string(calls);
        return r;
    }
    bool signed_in = true;
    int ready_after = 0; // the session token comes on this call (the launcher just started)
    int calls = 0;
    std::string asked;
};
// The server the launcher's choice names, as its listing says.
class SmashChoice final : public IOnlineChoice {
  public:
    OnlineEndpoints to{"https://smash.example", "https://id.infinitymp.dev", "", "https://id.infinitymp.dev", 39421};
    OnlineEndpoints For(const InfinityProfile &) override { return to; }
};
const std::string kOrigin = "https://smash.example";
const char *kTicketBody = R"({"ticket":"a1b2|Rafa Q|1766300000.00ff","expires":1766300000,"name":"Rafa Q"})";
} // namespace

TEST_CASE("smashmp: the server's ticket, as the game takes it") {
    CHECK(SmashTicketFrom(kTicketBody) == "a1b2|Rafa Q|1766300000.00ff");
    CHECK(SmashTicketFrom(R"({"ticket":"a1b2|Rafa|1766300000|1766299400.00ff"})") == "a1b2|Rafa|1766300000|1766299400.00ff");
    CHECK_FALSE(SmashTicketFrom(R"({"error":"no identity token"})"));
    CHECK_FALSE(SmashTicketFrom("not json"));
    CHECK_FALSE(SmashTicketFrom(R"({"ticket":"a1b2||1766300000.00ff"})"));         // no name
    CHECK_FALSE(SmashTicketFrom(R"({"ticket":"a1b2|Rafa|1766300000"})"));          // no signature
    CHECK_FALSE(SmashTicketFrom(R"({"ticket":"a1b2|Rafa\n|1766300000.00ff"})"));   // a control character
    CHECK_FALSE(SmashTicketFrom(R"({"ticket":"a1b2|Raf\u00e9|1766300000.00ff"})")); // not ASCII
    CHECK_FALSE(SmashTicketFrom(std::string(R"({"ticket":"a|b|)") + std::string(320, '1') + R"(.f"})"));
}

TEST_CASE("smashmp: the server is the one the Beholder's list names, its token never anybody else's") {
    const OnlineEndpoints listed = SmashChoice().to;
    CHECK(SmashServerFrom(listed) == SmashServer{"https://smash.example", "smash.example:39421"});
    const auto with = [&](auto &&change) {
        OnlineEndpoints to = listed;
        change(to);
        return SmashServerFrom(to);
    };
    CHECK(with([](auto &to) { to.server = "https://smash.example:8443/"; }) == SmashServer{"https://smash.example:8443", "smash.example:39421"});
    CHECK(with([](auto &to) { to.identity = "https://id.anarqz.dev"; })); // the same provider's former name
    CHECK(with([](auto &to) { to.server = "http://127.0.0.1:8140"; }) == SmashServer{"http://127.0.0.1:8140", "127.0.0.1:39421"});
    CHECK_FALSE(with([](auto &to) { to.server.clear(); }));                             // none listed yet
    CHECK_FALSE(with([](auto &to) { to.lobby_port = 0; }));                             // it says no lobby
    CHECK_FALSE(with([](auto &to) { to.server = "http://smash.example"; }));            // the token would go in the clear
    CHECK_FALSE(with([](auto &to) { to.server = "https://smash.example;x=1"; }));
    CHECK_FALSE(with([](auto &to) { to.identity.clear(); }));                           // accounts of its own
    CHECK_FALSE(with([](auto &to) { to.identity = "https://id.somebody.example"; }));   // another provider's
}

TEST_CASE("smashmp: the ticket file and the online start") {
    const fs::path install = Fresh("smash-ticket");
    const fs::path file = SmashTicketFile(install);
    CHECK(file == install / "config" / "infinity.ticket");
    REQUIRE(WriteSmashTicket(file, "a|b|1.f"));
    REQUIRE(WriteSmashTicket(file, "a|b|2.f"));
    CHECK(Text(file) == "a|b|2.f");
    CHECK_FALSE(fs::exists(fs::path(file) += ".tmp"));
    system::ProcessSpec spec;
    AddSmashOnline(spec, {"https://smash.example", "smash.example:39421"}, file);
    CHECK(spec.env["SSBU_ONLINE_TICKET_FILE"] == platform::ToUtf8(file));
    CHECK(spec.env["SSBU_OFFICIAL_LOBBY"] == "smash.example:39421");
    CHECK(spec.env["SSBU_NET_RELAY"] == "smash.example:39421");
}

TEST_CASE("smashmp: a ticket for the signed-in player, offline otherwise") {
    SmashTokens tokens;
    std::string player = "Rafa";
    std::vector<std::string> sent;
    int status = 200;
    SmashChoice choice;
    std::string asked_at;
    OpenSmashStart start(choice, tokens, [&] { return player; }, nullptr, [&](const std::string &origin, const std::string &token) {
        asked_at = origin;
        sent.push_back(token);
        return SmashAnswer{status, status == 200 ? kTicketBody : R"({"error":"slow down"})"};
    });
    CHECK(start.Ticket(kOrigin) == "a1b2|Rafa Q|1766300000.00ff");
    CHECK((tokens.asked == kOrigin && asked_at == kOrigin)); // the identity token is for that server alone
    CHECK(sent == std::vector<std::string>{"token1"});

    status = 401; // the token ended early: a new one, once
    CHECK_FALSE(start.Ticket(kOrigin));
    CHECK(sent == std::vector<std::string>{"token1", "token2", "token3"});
    status = 429;
    CHECK_FALSE(start.Ticket(kOrigin));
    status = 0; // out of reach
    CHECK_FALSE(start.Ticket(kOrigin));
    tokens.signed_in = false;
    const size_t before = sent.size();
    CHECK_FALSE(start.Ticket(kOrigin));
    CHECK(sent.size() == before);

    std::string why;
    LaunchContext online;
    CHECK(start.Applies(InstallFacts{}, online, &why));
    player.clear();
    CHECK(start.Applies(InstallFacts{}, online, &why)); // it is the one to say that nobody is signed in
    player = "Rafa";
    LaunchContext offline;
    offline.with_mod = false;
    CHECK_FALSE(start.Applies(InstallFacts{}, offline, &why));
    LaunchContext own;
    own.front_end = true;
    CHECK_FALSE(start.Applies(InstallFacts{}, own, &why));
}

TEST_CASE("smashmp: the ticket is renewed while the game runs, sooner after a failure") {
    SmashTokens tokens;
    std::vector<int> answers = {0, 200, 200};
    size_t asked = 0;
    SmashChoice choice;
    OpenSmashStart start(
        choice, tokens, [] { return std::string("Rafa"); }, nullptr,
        [&](const std::string &, const std::string &) {
            const int s = asked < answers.size() ? answers[asked] : 200;
            ++asked;
            return SmashAnswer{s, kTicketBody};
        },
        std::chrono::milliseconds(20), std::chrono::milliseconds(1));
    const fs::path file = SmashTicketFile(Fresh("smash-renew"));
    int checks = 0;
    start.KeepFresh([&] { return start.Renewal(kOrigin); }, std::chrono::milliseconds(20), file, [&] { return ++checks <= 3; });
    CHECK(asked == 3);
    CHECK(checks == 4);
    CHECK(Text(file) == "a1b2|Rafa Q|1766300000.00ff");
}

TEST_CASE("smashmp: Play right after the launcher starts waits for the session's token") {
    SmashTokens tokens;
    tokens.ready_after = 3;
    std::string player = "Rafa";
    SmashChoice choice;
    OpenSmashStart start(choice, tokens, [&] { return player; }, nullptr, [](const std::string &, const std::string &) { return SmashAnswer{200, kTicketBody}; });
    std::atomic<bool> cancelled{false};
    CHECK(start.Ticket(kOrigin, &cancelled) == "a1b2|Rafa Q|1766300000.00ff");
    CHECK(tokens.calls == 4);
    tokens.calls = 0;
    CHECK_FALSE(start.Ticket(kOrigin)); // without a wait: offline at once
    tokens.calls = 0;
    player.clear(); // signed out: no wait
    CHECK_FALSE(start.Ticket(kOrigin, &cancelled));
    CHECK(tokens.calls == 1);
}

TEST_CASE("smashmp: the launcher closing keeps the game's ticket until the game ends, then lets go at once") {
    SmashTokens tokens;
    std::atomic<int> asked{0}, checks{0};
    SmashChoice choice;
    OpenSmashStart start(
        choice, tokens, [] { return std::string("Rafa"); }, nullptr,
        [&](const std::string &, const std::string &) {
            ++asked;
            return SmashAnswer{200, kTicketBody};
        },
        std::chrono::hours(1), std::chrono::seconds(30), std::chrono::milliseconds(1));
    const fs::path file = SmashTicketFile(Fresh("smash-close"));
    std::thread renewer([&] { start.KeepFresh([&] { return start.Renewal(kOrigin); }, std::chrono::hours(1), file, [&] { return ++checks <= 3; }); });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(checks == 0); // a renewal an hour away: nothing to look at yet
    const auto closed = std::chrono::steady_clock::now();
    start.Close();
    renewer.join();
    CHECK(checks == 4); // looked at every millisecond once closing, until the game ended
    CHECK(asked == 0);  // no ticket was due
    CHECK(std::chrono::steady_clock::now() - closed < std::chrono::seconds(5));
}