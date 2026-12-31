#include <mutex>
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>

#include <miniz.h>

#include "core/games/ApprovedMods.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameService.h"
#include "core/games/RecompSupport.h"
#include "core/online/DiscordStatus.h"

extern "C" {
#include "updater/upd_crypto.h"
}

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

// Two keys of no use, and what the first signed (made with another program than the launcher's check: Python's
// cryptography): starblazer 1.2.0 and 1.10.0, each a file for Windows and one for Linux.
const std::string kKey = "ToZRB4exjjEQv6InFciHK6BXNs_kEqNI2jwVNW_rX-A", kOther = "m7rqKXVYmraOnaw1FOVfbxkwBwRYRLOu6yBHiJYXKy8";
const std::string kSeal120 = "0zVZsxnkaMuPiOl-yvJYjIPtIas3YskmP7Hbg3d15MlFjW0dqV9_t1JRkNWY6EHaGgT2RhFBqJvuhx85da4RDQ";
const std::string kSeal1100 = "rqVtaeGTpfeR1ifsTxoBWmLc16ADMvrwdMwi9jeE5j9r8c3RA5qDdpdx8f82JXNhOIydoRag0P-U05wV2xJQDQ";
const std::string kSealHaiku = "eGTQoIydr6eO_pNUIhl1RFRpLPVsSIYD6RQUzBDJCwS1kL2Q9sYwDbBceyQm4ALDerIfSnVTeCKQ2r3H5NvHBQ"; // 1.2.0, its second file for "haiku-x64"
const std::string kSeal120Other = "fqUVN6A_9RwJGNeljR8K4VzuTUnhXlrcLqa8kKhWSpZw-uGnARqfo41k946EgBeBRP4XhVTTY0kfJHumtph8Aw";

std::string Hash(const char *two) {
    std::string out;
    for (int i = 0; i < 32; ++i) out += two;
    return out;
}

std::string Entry(const std::string &version, const char *windows, int windows_size, const char *linux_, int linux_size, const std::string &seal) {
    auto file = [&](const char *system, const char *hash, int size) {
        return R"({"system":")" + std::string(system) + R"(","name":"starblazer-)" + version + "-" + system + R"(.zip","size":)" + std::to_string(size) +
               R"(,"sha256":")" + Hash(hash) + "\"}";
    };
    return R"({"app":"starblazer","name":"Star Blazer","developer":"Ann","verified":true,"state":"ok","version":")" + version + R"(","repo":"somebody/starblazer","tag":"v)" + version +
           R"(","approved":1766500000,"signer":"x","seal":")" + seal + R"(","files":[)" + file("windows-x64", windows, windows_size) + "," +
           file("linux-x64", linux_, linux_size) + "]}";
}

const std::string k120 = Entry("1.2.0", "11", 1000, "0a", 2000, kSeal120), k1100 = Entry("1.10.0", "22", 1100, "0b", 2100, kSeal1100);

std::string List(const std::string &entries) { return R"({"format":1,"platform":"pc","builds":[)" + entries + "]}"; }

std::string Withdrawn(const char *a, const char *b) {
    return R"({"app":"starblazer","name":"Star Blazer","state":"withdrawn","scope":"version","version":"1.2.0","reason":"It crashes.","sha256":[")" +
           Hash(a) + "\",\"" + Hash(b) + "\"]}";
}
const char *kPaused = R"({"app":"starblazer","name":"Star Blazer","state":"paused","scope":"app","reason":""})";

std::string Changed(std::string text, const std::string &from, const std::string &to) {
    const size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

ApprovedList Parse(const std::string &entries) {
    auto list = ParseApprovedList(List(entries), {kOther, kKey});
    REQUIRE(list);
    return *list;
}

} // namespace

TEST_CASE("approved mods: a file counts only under Infinity's seal, with nothing the seal is about changed") {
    const ApprovedList list = Parse(k120);
    REQUIRE(list.builds.size() == 1);
    const ApprovedBuild &b = list.builds.front();
    CHECK(SealText(b) == "infinity seal 1\npc\nstarblazer\n1.2.0\n" + Hash("0a") + "  2000  linux-x64\n" + Hash("11") + "  1000  windows-x64\n");
    CHECK(b.repo == "somebody/starblazer");
    CHECK(list.Of("starblazer") == &b);
    CHECK(list.Of("starblaze") == nullptr);

    const std::pair<const char *, const char *> changes[] = {
        {"\"app\":\"starblazer\"", "\"app\":\"starblazes\""}, {"1111", "1112"}, {":1000,", ":1001,"}, {"\"windows-x64\"", "\"linux-arm64\""},
        {"\"seal\":\"0z", "\"seal\":\"0y"}, {"\"seal\"", "\"signer2\""}, {"\"files\":[", "\"files\":[],\"others\":["}};
    for (const auto &[from, to] : changes) {
        CAPTURE(from);
        CHECK(Parse(Changed(k120, from, to)).builds.empty());
    }
    // a system of a later launcher: what this one has a file for still comes
    const ApprovedList later = Parse(Changed(Entry("1.2.0", "11", 1000, "0a", 2000, kSealHaiku), "\"linux-x64\"", "\"haiku-x64\""));
    REQUIRE(later.builds.size() == 1);
    CHECK(later.builds.front().files.size() == 2);
    CHECK(Parse(Entry("1.3.0", "11", 1000, "0a", 2000, kSeal120)).builds.empty()); // another version's
    CHECK(Parse(Entry("1.2.0", "11", 1000, "0a", 2000, kSeal120Other)).builds.size() == 1); // both keys count here

    CHECK(ParseApprovedList(List(k120), {kOther})->builds.empty());
    CHECK(ParseApprovedList(List(k120), {"", "short"})->builds.empty());
    CHECK(ParseApprovedList(List(k120), {})->builds.empty()); // no key: nothing at all
}

TEST_CASE("approved mods: the launcher's own key is a whole one, and the tests' keys count for nothing in it") {
    REQUIRE(SealKeys().size() == 1);
    uint8_t key[33];
    for (const std::string &k : SealKeys()) {
        CAPTURE(k);
        CHECK(k.size() == 43);
        CHECK(upd_b64url_decode(k.c_str(), key, sizeof key) == 32);
        CHECK(k != kKey);
        CHECK(k != kOther);
    }
    CHECK(ParseApprovedList(List(k120), Seals())->builds.empty()); // a seal that is there is a good one, needed or not
}

TEST_CASE("approved mods: while seals are not needed, a version without one is taken, and a wrong one still is not") {
    const std::string without = Entry("1.2.0", "11", 1000, "0a", 2000, "");
    CHECK(Parse(without).builds.empty());
    CHECK(ParseApprovedList(List(without), Seals())->builds.size() == 1); // the launcher's own rule now
    const SealCheck open({kKey}, false);
    CHECK(ParseApprovedList(List(without), open)->builds.size() == 1);
    CHECK(ParseApprovedList(List(Changed(k120, "\"seal\":\"" + kSeal120 + "\",", "")), open)->builds.size() == 1);
    CHECK(ParseApprovedList(List(k120), open)->builds.size() == 1);
    CHECK(ParseApprovedList(List(Entry("1.3.0", "11", 1000, "0a", 2000, kSeal120)), open)->builds.empty());
    CHECK(ParseApprovedList(List(Changed(without, "1111", "111g")), open)->builds.empty()); // and it is held to the rest
    // what was taken back is, whoever else has the file
    CHECK(ParseApprovedList(List(without + "," + Withdrawn("11", "0a")), open)->About("starblazer", Hash("11")));
}

TEST_CASE("approved mods: whose an app is, and whether Infinity knows them") {
    const ApprovedBuild known = Parse(k120).builds.front();
    CHECK((known.trusted && known.developer == "Ann" && known.Whose() == "Ann"));
    const ApprovedBuild untold = Parse(Changed(k120, "\"developer\":\"Ann\",\"verified\":true,", "")).builds.front();
    CHECK_FALSE(untold.trusted); // not said: a community mod
    CHECK(untold.Whose() == "somebody"); // its repository's owner
    CHECK_FALSE(Parse(Changed(k120, "\"verified\":true", "\"verified\":\"true\"")).builds.front().trusted);
    const ApprovedBuild authors = Parse(Changed(k120, "\"developer\":\"Ann\"", "\"authors\":[{\"name\":\"Bob\"}]")).builds.front();
    CHECK((authors.Whose() == "somebody" && authors.authors == "Bob")); // what a developer typed is nobody's name
}

TEST_CASE("approved mods: what the seal does not cover cannot reach another place, and odd entries leave the rest alone") {
    // sealed, but the address or the name would lead elsewhere
    const std::pair<const char *, const char *> changes[] = {
        {"somebody/starblazer", "../somebody/x"}, {"somebody/starblazer", "somebody/.."}, {"somebody/starblazer", "somebody/a/b"}, {"somebody/starblazer", "some body/x"},
        {"\"tag\":\"v1.2.0\"", "\"tag\":\"v1.2.0/../x\""}, {"\"tag\":\"v1.2.0\"", "\"tag\":\"v1.2.1\""},
        {"\"name\":\"starblazer-", "\"name\":\"../starblazer-"}, {"\"name\":\"starblazer-", "\"name\":\"..\\\\x-"}, {"\"name\":\"starblazer-", "\"name\":\".x-"}};
    for (const auto &[from, to] : changes) {
        CAPTURE(to);
        CHECK(Parse(Changed(k120, from, to)).builds.empty());
    }
    const ApprovedList list = Parse(R"({"app":"other","state":"later"},7,{},)" + std::string(kPaused) + "," + k1100);
    CHECK(list.builds.size() == 1);
    CHECK(list.taken_back.size() == 1);
    for (const char *text : {"", "[]", "{}", R"({"format":2,"platform":"pc","builds":[]})", R"({"format":1,"platform":"switch","builds":[]})", R"({"format":1,"platform":"pc"})"})
        CHECK_FALSE(ParseApprovedList(text, {kKey}));
    CHECK(ParseApprovedList(List(""), {kKey}));
}

TEST_CASE("approved mods: a version taken back is about its files, a pause about the whole app") {
    const ApprovedList list = Parse(Withdrawn("11", "0a") + "," + k1100);
    REQUIRE(list.About("starblazer", Hash("11")));
    CHECK(list.About("starblazer", Hash("11"))->reason == "It crashes.");
    CHECK_FALSE(list.About("starblazer", Hash("11"))->paused);
    CHECK(list.About("starblazer", Hash("22")) == nullptr);
    CHECK(list.About("another", Hash("0a")) == nullptr); // which has the same file, and has not taken it back
    const ApprovedList paused = Parse(kPaused);
    REQUIRE(paused.About("starblazer", Hash("99")));
    CHECK(paused.About("starblazer", Hash("99"))->paused);
    CHECK(paused.About("another", Hash("99")) == nullptr);
    // a version without its files is not the whole app
    CHECK(Parse(R"({"app":"starblazer","state":"withdrawn","scope":"version","sha256":[]})").taken_back.empty());
}

TEST_CASE("approved mods: the file for the player's system, installed by itself only over an older approved one") {
    ModSpec mod;
    mod.id = "starblazermp", mod.name = "StarBlazerMP", mod.app = "starblazer", mod.asset.repo = "somebody/starblazer";
    CHECK_FALSE(OwnMod(mod));
    const ApprovedList list = Parse(k120);
    const auto windows = ApprovedAsset(mod, list, Platform::WindowsX64), linux_ = ApprovedAsset(mod, list, Platform::LinuxX64);
    REQUIRE((windows && linux_));
    CHECK(windows->sha256 == Hash("11"));
    CHECK(windows->Url() == "https://github.com/somebody/starblazer/releases/download/v1.2.0/starblazer-1.2.0-windows-x64.zip");
    CHECK(linux_->sha256 == Hash("0a"));
    CHECK(linux_->size == 2000);
    CHECK_FALSE(ApprovedAsset(mod, list, Platform::LinuxArm64));
    CHECK_FALSE(ApprovedAsset(mod, Parse(Changed(k120, "windows-x64.zip", "windows-x64.exe")), Platform::WindowsX64)); // not an archive
    CHECK_FALSE(ApprovedAsset(mod, Parse(k120 + "," + Withdrawn("11", "0a")), Platform::WindowsX64)); // said both ways
    ModSpec unknown = mod;
    unknown.app.clear();
    CHECK_FALSE(ApprovedAsset(unknown, list, Platform::WindowsX64));

    GameDescriptor game;
    game.infinity.mod = mod;
    InstallFacts facts;
    facts.game = &game;
    CHECK(TakesApproved(facts, *windows));
    facts.mod_taken_version = "1.2.0"; // had before
    CHECK(TakesApproved(facts, *windows));
    facts.mod_taken_version = "1.10.0"; // a newer one had before, and gone since
    CHECK_FALSE(TakesApproved(facts, *windows));
    CHECK(OlderThanTaken(facts, *windows));
    facts.mod_taken_version.clear();
    facts.mod_installed = true, facts.mod_version = "0.1.0";
    CHECK_FALSE(TakesApproved(facts, *windows)); // the player's own copy
    facts.mod_sha256 = Hash("44");
    CHECK(TakesApproved(facts, *windows));
    facts.mod_taken_version = "1.2.0"; // had in another folder: this one has an older one, and may come up to it
    CHECK(TakesApproved(facts, *windows));
    facts.mod_taken_sha256 = Hash("11"); // had in this one, whatever its folder says
    CHECK_FALSE(TakesApproved(facts, *windows));
    facts.mod_taken_version.clear(), facts.mod_taken_sha256.clear();
    facts.mod_version = "1.10.0"; // an older version offered again is not an update
    CHECK_FALSE(TakesApproved(facts, *windows));
    facts.mod_sha256 = Hash("11");
    CHECK_FALSE(TakesApproved(facts, *windows));
}

// A list as an Identity Provider gave it, sealed with the key named: kept in a file by the script that runs both.
TEST_CASE("approved mods: a list from a running Identity Provider" * doctest::skip(!std::getenv("INFINITY_TEST_LIST") || !std::getenv("INFINITY_TEST_SEAL_KEY"))) {
    std::ifstream in(std::getenv("INFINITY_TEST_LIST"), std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const auto list = ParseApprovedList(text, Seals(std::getenv("INFINITY_TEST_SEAL_KEY")));
    REQUIRE(list);
    std::printf("listed %zu, taken back %zu\n", list->builds.size(), list->taken_back.size());
    CHECK(list->builds.size() + list->taken_back.size() == 1); // one or the other, as the script has it
    CHECK(ParseApprovedList(text, {kKey})->builds.empty()); // while seals are needed
}

TEST_CASE("approved mods: the list is asked for when it is old, and the last one stays when it does not come") {
    const fs::path kept = fs::temp_directory_path() / "infinity-tests" / "approved-kept.json";
    fs::create_directories(kept.parent_path());
    fs::remove(kept);
    std::atomic<int> asked{0};
    std::atomic<bool> away{false};
    ApprovedMods mods([&]() -> std::optional<std::string> {
        ++asked;
        if (away) return std::nullopt;
        return List(k120 + "," + Withdrawn("22", "0b"));
    }, kept, {kKey});
    CHECK(mods.Snapshot().phase == update::AskPhase::Idle);
    CHECK(mods.Snapshot().list == nullptr);
    const auto ask = [&](bool again) {
        mods.Ask(again);
        mods.Wait(std::chrono::seconds(10));
        return mods.Snapshot();
    };
    CHECK(ask(false).phase == update::AskPhase::Known);
    REQUIRE(ask(false).list);
    CHECK(asked == 1);
    away = true;
    const ApprovedSnapshot failed = ask(true);
    CHECK(asked == 2);
    CHECK(failed.phase == update::AskPhase::Failed);
    REQUIRE(failed.list);
    CHECK(failed.list->builds.size() == 1);

    // the next start, without a connection: what was taken back still is, and nothing is offered
    ApprovedMods later([]() -> std::optional<std::string> { return std::nullopt; }, kept, {kKey});
    CHECK(later.Snapshot().phase == update::AskPhase::Idle);
    REQUIRE(later.Snapshot().list);
    CHECK(later.Snapshot().list->builds.empty());
    CHECK(later.Snapshot().list->About("starblazer", Hash("22")));
    std::ofstream(kept) << "half a li";
    CHECK(ApprovedMods([]() -> std::optional<std::string> { return std::nullopt; }, kept, {kKey}).Snapshot().list == nullptr);
    fs::remove(kept);
}

TEST_CASE("approved mods: who plays with a Nintendo Switch is the console's own list, and is kept") {
    const auto said = [](const std::string &entries) { return R"({"format":1,"platform":"switch","patches":[)" + entries + "]}"; };
    const std::string ok = R"({"state":"ok","app":"starblazer","version":"1.0.0"})", away = R"({"state":"withdrawn","scope":"app","app":"spaceracer","reason":"x"})";
    const auto apps = ParseExtras(said(ok + "," + away));
    REQUIRE((apps && apps->size() == 1 && apps->contains("starblazer")));
    CHECK((apps->at("starblazer").on_switch && apps->at("starblazer").on_ps5.empty() && apps->at("starblazer").tools.empty()));
    CHECK(ParseExtras(said(R"({"state":"paused","app":"starblazer"},{"state":"ok","app":"../x"},{"state":"ok"})"))->empty());
    CHECK(ParseExtras(said(""))->empty());
    CHECK_FALSE(ParseExtras(""));
    CHECK_FALSE(ParseExtras(R"({"format":1,"platform":"pc","patches":[]})")); // the other list
    CHECK_FALSE(ParseExtras(R"({"format":2,"platform":"switch","patches":[]})"));

    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "crossplay", kept = root / "approved-mods.json";
    fs::remove_all(root);
    std::mutex mutex;
    std::optional<std::string> answer = said(ok);
    int asked = 0;
    const auto list = [] { return std::optional(List(k120)); };
    const auto crossplay = [&] {
        std::lock_guard lock(mutex);
        ++asked;
        return answer;
    };
    {
        ApprovedMods mods(list, kept, {kKey}, {}, {}, {}, crossplay);
        CHECK(mods.Snapshot().extras == nullptr);
        const auto ask = [&](std::optional<std::string> says, int calls) { // it comes after the answer
            { std::lock_guard lock(mutex); answer = std::move(says); }
            mods.Ask(true);
            for (int i = 0; i < 500; ++i) {
                { std::lock_guard lock(mutex); if (asked >= calls) break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            return mods.Snapshot().extras;
        };
        const auto first = ask(said(ok), 1);
        REQUIRE(first);
        CHECK(first->contains("starblazer"));
        CHECK(ask(std::nullopt, 2) == first); // no answer: as it was
        CHECK(ask("<html>", 3) == first);     // nor what is no list
        CHECK(ask("", 4)->empty());           // a network without that list
        CHECK(ask(said(ok), 5)->contains("starblazer"));
    }
    {
        ApprovedMods offline([]() -> std::optional<std::string> { return std::nullopt; }, kept, {kKey}, {}, {}, {}, crossplay);
        REQUIRE(offline.Snapshot().extras); // the next start, before anybody is asked
        CHECK(offline.Snapshot().extras->contains("starblazer"));
    }
    fs::remove_all(root);
}
namespace {

const char *kManifest = R"({"format":1,"name":"Test","repo":"InfinityMP/recomp","start":{"program":["game.exe","game"]},
  "prepare":{"program":["setup.exe"],"args":[],"done":["{install}/built.bin"]}})";
const char *kProfile = R"({"id":"test","name":"Test","repo":"InfinityMP/recomp","protocol":"none",
  "packages":{"windows-x64":[{"repo":"InfinityMP/recomp","tag":"v1","name":"pkg.zip","size":1,"sha256":
     "0000000000000000000000000000000000000000000000000000000000000000"}],
    "linux-x64":[{"repo":"InfinityMP/recomp","tag":"v1","name":"pkg-linux.zip","size":1,"sha256":
     "0000000000000000000000000000000000000000000000000000000000000000"}]},
  "mod":{"id":"starblazermp","name":"StarBlazerMP","version":"0.9.0","app":"starblazer","asset":{"repo":"somebody/starblazer","tag":"v0.9.0",
     "name":"pinned.zip","size":1,"sha256":"0000000000000000000000000000000000000000000000000000000000000000"},"mods_dir":"{install}/mods",
     "launch_args":["--mod","starblazermp"]}})";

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

// "Downloads" by copying a prepared file: whose hash it is asked for is what is tested.
class Downloads final : public system::IDownloader {
  public:
    fs::path source;
    bool fail = false;
    std::vector<std::string> hashes;
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &, const std::atomic<bool> &) override {
        system::DownloadResult out;
        hashes.push_back(r.expected_sha256);
        out.status = fail ? system::DownloadResult::Status::HttpError : system::DownloadResult::Status::Done;
        if (fail) return out;
        fs::create_directories(r.destination.parent_path());
        fs::copy_file(source, r.destination, fs::copy_options::overwrite_existing);
        return out;
    }
};

class Processes final : public system::IProcessLauncher {
  public:
    system::ProcessSpec last;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler, std::string *) override {
        class Ended final : public system::IProcess {
          public:
            int64_t Pid() const override { return 1; }
            std::optional<int> ExitCode() override { return 0; }
            std::optional<int> Wait(int) override { return 0; }
            void Stop(bool) override {}
        };
        last = spec;
        return std::make_unique<Ended>();
    }
    bool WithMod() const { return std::find(last.args.begin(), last.args.end(), "--mod") != last.args.end(); }
};

class FixedList final : public IApprovedMods {
  public:
    void Ask(bool) override {}
    ApprovedSnapshot Snapshot() const override { return now; }
    void Wait(std::chrono::milliseconds) const override {}
    void Say(const std::string &entries) { now = {update::AskPhase::Known, std::make_shared<const ApprovedList>(Parse(entries))}; }
    ApprovedSnapshot now;
};

void MakeZip(const fs::path &zip, const std::map<std::string, std::string> &entries) {
    fs::remove(zip);
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The game set up for this computer's system, without its online mod.
struct Game {
    fs::path root, install, mod;
    BuiltInCatalog catalog{{{kManifest, kProfile}}};
    MemoryStore store;
    NoProbe probe;
    Downloads downloads;
    Processes processes;
    FixedList list;
    std::unique_ptr<GameLibrary> library;
    std::unique_ptr<GameService> service;

    explicit Game(const char *name) : root(fs::temp_directory_path() / "infinity-tests" / name), install(root / "game"), mod(install / "mods" / "starblazermp") {
        REQUIRE(catalog.Errors().empty());
        fs::remove_all(root);
        fs::create_directories(install);
#ifdef _WIN32
        const char *program = "game.exe";
#else
        const char *program = "game";
#endif
        for (const char *f : {program, "built.bin"}) std::ofstream(install / f) << "x";
        std::ofstream(install / "recomplauncher.json") << kManifest;
        downloads.source = root / "mod.zip";
        LibraryEntry e;
        e.game_id = "test", e.install = install;
        store.entries.push_back(e);
        library = std::make_unique<GameLibrary>(catalog, store, root / "no-rl");
        service = std::make_unique<GameService>(*library, probe, downloads, processes, root / "data");
        service->SetApproved(&list);
    }
    const LibraryGame &Now() {
        service->Refresh();
        return *service->Find("test");
    }
    SetupSnapshot SetUp() {
        std::string error;
        REQUIRE_MESSAGE(service->StartSetup("test", {}, {}, false, &error), error);
        for (int i = 0; i < 500 && service->Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        service->Refresh();
        return service->Setup();
    }
    void Play() {
        std::string error;
        REQUIRE_MESSAGE(service->Play("test", {}, &error), error);
        for (int i = 0; i < 500 && service->Playing().phase != PlaySnapshot::Phase::Ended; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        REQUIRE(service->Playing().phase == PlaySnapshot::Phase::Ended);
        service->Refresh();
    }
};

} // namespace

TEST_CASE("play: every game of Infinity's is told whether Discord shows it, one not on the SDK too") {
    class Kept final : public settings::ISettings {
      public:
        std::string Get(std::string_view key) const override {
            const auto it = values.find(std::string(key));
            return it == values.end() ? "" : it->second;
        }
        void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
        std::map<std::string, std::string> values;
    } settings;
    online::DiscordStatus discord(settings);
    Game g("discord-status");
    REQUIRE(g.Now().facts.game->infinity.sdk == Sdk::None);
    g.service->SetNetwork([] { return std::map<std::string, std::string>{{"INFINITY_BEHOLDER", "https://b.example"}}; });
    g.service->SetChoices([&] { return discord.Environment(); });
    CHECK(discord.On()); // until the player says otherwise
    g.Play();
    CHECK(g.processes.last.env.at("INFINITY_DISCORD") == "1");
    CHECK_FALSE(g.processes.last.env.contains("INFINITY_BEHOLDER")); // the network is the SDK's games' alone
    discord.Turn(false);
    CHECK(settings.values.at("discord") == "off");
    g.Play();
    CHECK(g.processes.last.env.at("INFINITY_DISCORD") == "0");
    discord.Turn(true);
    CHECK(settings.values.at("discord").empty());
    g.Play();
    CHECK(g.processes.last.env.at("INFINITY_DISCORD") == "1");
}

TEST_CASE("approved mods: a game plays without another author's mod until Infinity approved one, whatever the library pins") {
    Game g("approved-none");
    CHECK(g.Now().ReadyToPlay());
    CHECK(g.service->Plan("test").Empty());
    CHECK_FALSE(g.service->Approval("test").asset);
    g.service->ChooseModRelease("test", g.Now().facts.game->infinity.mod->asset, ChosenBy::Player); // the pinned one, asked for by a page
    CHECK(g.service->Plan("test").Empty());
    g.Play();
    CHECK_FALSE(g.processes.WithMod());

    // and the setup itself takes nothing that was not given to it
    SetupJob job(g.downloads, g.processes);
    SetupRequest req;
    req.game = g.Now().facts.game;
    req.install = g.install;
    req.build = false;
    req.downloads = g.root / "downloads";
    REQUIRE(job.Start(req));
    for (int i = 0; i < 500 && job.Snapshot().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(job.Snapshot().phase == SetupSnapshot::Phase::Failed);
    CHECK(g.downloads.hashes.empty());
}

TEST_CASE("approved mods: approved, installed; updated; taken back, put away and played without") {
    Game g("approved-life");
    g.list.Say(k120);
    SetupPlan plan = g.service->Plan("test");
    REQUIRE((plan.install_mod && plan.mod));
    CHECK_FALSE((plan.package || plan.build));
    const std::string first = plan.mod->sha256;
#ifdef _WIN32
    CHECK(first == Hash("11"));
#else
    CHECK(first == Hash("0a"));
#endif

    // the archive lies about itself: its version, and which approved file it is
    MakeZip(g.root / "mod.zip", {{"starblazermp/mod.json", R"({"version":"99","keep":["settings.ini","code.dll"]})"},
                                 {"starblazermp/.infinity-approved", Hash("77") + "\n99\n"}, {"starblazermp/code.dll", "one"}, {"starblazermp/settings.ini", "default"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(g.downloads.hashes == std::vector<std::string>{first});
    CHECK(g.Now().facts.mod_sha256 == first);
    CHECK(g.Now().facts.mod_version == "1.2.0");
    CHECK(g.service->Plan("test").Empty());
    g.Play();
    CHECK(g.processes.WithMod());

    // the next one comes by itself, whatever the mod wrote in its folder of itself, and says which files of the old one stay
    std::ofstream(g.mod / "settings.ini") << "mine";
    std::ofstream(g.mod / kApprovedMarker, std::ios::trunc) << Hash("77") << "\n999.0.0\n";
    g.list.Say(k1100);
    MakeZip(g.root / "mod.zip", {{"starblazermp/mod.json", R"({"keep":["settings.ini"]})"}, {"starblazermp/code.dll", "two"}, {"starblazermp/settings.ini", "default"}});
    REQUIRE(g.service->Plan("test").mod);
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(g.Now().facts.mod_version == "1.10.0");
    CHECK(Read(g.mod / "code.dll") == "two");
    CHECK(Read(g.mod / "settings.ini") == "mine");
    g.list.Say(k120); // a server that offers the older one again
    CHECK(g.service->Plan("test").Empty());

    // paused: the game starts, without it
    g.list.Say(kPaused);
    REQUIRE(g.service->Approval("test").taken_back);
    CHECK(g.service->Plan("test").Empty());
    CHECK(fs::exists(g.mod));
    g.Play();
    CHECK_FALSE(g.processes.WithMod());
    CHECK_FALSE(fs::exists(g.mod));
    CHECK(g.service->Approval("test").taken_back); // still said
    CHECK(g.Now().ReadyToPlay());

    // a server that takes the newer one back and offers the older one, which was sealed once too: nothing
    g.list.Say(k120 + "," + Withdrawn("22", "0b"));
    CHECK(g.service->Approval("test").taken_back);
    CHECK_FALSE(g.service->Approval("test").asset);
    CHECK(g.service->Plan("test").Empty());

    // over: back by itself, with the player's settings
    g.list.Say(k1100);
    CHECK_FALSE(g.service->Approval("test").taken_back);
    REQUIRE(g.service->Plan("test").mod);
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(Read(g.mod / "settings.ini") == "mine");
    g.Play();
    CHECK(g.processes.WithMod());

    // no answer from the network: what is there stays
    g.list.now = {update::AskPhase::Failed, nullptr};
    g.Play();
    CHECK(g.processes.WithMod());

    // the mod wiped or rewrote the launcher's word in its folder: taken back all the same, and said so
    for (const std::string &word : {std::string(), std::string("nonsense\n999\n"), Hash("77") + "\n999.0.0\n"}) {
        CAPTURE(word);
        if (!fs::exists(g.mod)) fs::create_directories(g.mod);
        std::ofstream(g.mod / kApprovedMarker, std::ios::trunc) << word;
        g.list.Say(Withdrawn("22", "0b"));
        g.Now();
        CHECK(g.service->Approval("test").taken_back);
        g.Play();
        CHECK_FALSE(g.processes.WithMod());
        CHECK_FALSE(fs::exists(g.mod));
        CHECK(g.service->Approval("test").taken_back);
    }
}

TEST_CASE("approved mods: an update keeps what the old version kept, and none of its code") {
    Game g("approved-keeps");
    g.list.Say(k120);
    MakeZip(g.root / "mod.zip", {{"mod.json", R"({"keep":["saves/*","code.dll","extra.dll"]})"}, {"code.dll", "one"}, {"extra.dll", "one"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    fs::create_directories(g.mod / "saves");
    std::ofstream(g.mod / "saves" / "slot1") << "mine";
    g.list.Say(k1100);
    MakeZip(g.root / "mod.zip", {{"mod.json", "{}"}, {"code.dll", "two"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(Read(g.mod / "saves" / "slot1") == "mine");
    CHECK(Read(g.mod / "code.dll") == "two");
    CHECK_FALSE(fs::exists(g.mod / "extra.dll"));
    CHECK(g.Now().facts.mod_version == "1.10.0");
}

TEST_CASE("approved mods: of a version taken back only what the next one asks for stays") {
    Game g("approved-taken-back");
    g.list.Say(k120);
    MakeZip(g.root / "mod.zip", {{"mod.json", R"({"keep":["plugins/*","settings.ini"]})"}, {"plugins/bad.dll", "bad"}, {"settings.ini", "default"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    std::ofstream(g.mod / "settings.ini") << "mine";
    std::ofstream(g.mod / "other.sav") << "mine too";
    fs::remove(g.mod / kApprovedMarker);
    g.list.Say(Withdrawn("11", "0a"));
    g.Play(); // put away
    g.list.Say(k1100 + "," + Withdrawn("11", "0a"));

    // a download that fails does not bring it back
    const std::string first = g.store.entries[0].mod_sha256;
    g.downloads.fail = true;
    REQUIRE(g.service->Plan("test").mod);
    CHECK(g.SetUp().phase == SetupSnapshot::Phase::Failed);
    CHECK_FALSE(fs::exists(g.mod));
    CHECK(g.store.entries[0].mod_sha256 == first);
    CHECK(g.service->Approval("test").taken_back);
    g.downloads.fail = false;
    g.service->ChooseModRelease("test", *g.service->Approval("test").asset, ChosenBy::Player);
    MakeZip(g.root / "mod.zip", {{"mod.json", R"({"keep":["settings.ini"]})"}, {"settings.ini", "default"}});
    REQUIRE(g.service->Plan("test").mod);
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK_FALSE(fs::exists(g.mod / "plugins"));
    CHECK(Read(g.mod / "settings.ini") == "mine");
    CHECK_FALSE(g.service->Approval("test").taken_back);
    CHECK(g.store.entries[0].mod_version == "1.10.0");
    CHECK(Read(AwayFolder(g.Now().facts) / "other.sav") == "mine too"); // what the new one did not ask for is not lost
}

TEST_CASE("approved mods: an update cut off between its two moves loses nothing of the player's") {
    Game g("approved-cut-off");
    g.list.Say(k120);
    MakeZip(g.root / "mod.zip", {{"mod.json", R"({"keep":["settings.ini"]})"}, {"settings.ini", "default"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    std::ofstream(g.mod / "settings.ini") << "mine";
    fs::rename(g.mod, g.install / "mods" / ".infinity-old-starblazermp");
    g.list.Say(k1100);
    g.service->Refresh();
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(Read(g.mod / "settings.ini") == "mine");
    CHECK(g.Now().facts.mod_version == "1.10.0");
}

TEST_CASE("approved mods: the library knows the version though the launcher is closed right after it") {
    Game g("approved-closed");
    g.list.Say(k120);
    MakeZip(g.root / "mod.zip", {{"mod.json", "{}"}});
    REQUIRE(g.service->StartSetup("test", {}, {}, false, nullptr));
    for (int i = 0; i < 500 && g.service->Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(g.store.entries[0].mod_version.empty());
    g.service.reset();
    CHECK(g.store.entries[0].mod_version == "1.2.0");
}

TEST_CASE("approved mods: a game that was removed and added again takes nothing older than it had") {
    Game g("approved-removed");
    g.list.Say(k1100);
    MakeZip(g.root / "mod.zip", {{"mod.json", "{}"}, {"code.dll", "two"}});
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    const std::string had = g.store.entries.at(0).mod_sha256;

    REQUIRE(g.service->Remove("test"));
    CHECK(g.service->Games().empty());
    CHECK(g.service->Find("test") == nullptr);
    REQUIRE(g.store.entries.size() == 1); // remembered, and in no list
    CHECK(g.store.entries[0].gone);
    // the file says it apart from the games, so that an older launcher shows none, and it survives being read
    const std::string text = WriteLibraryJson(g.store.entries);
    CHECK(text.find("\"games\": []") != std::string::npos);
    g.store.entries = ReadLibraryJson(text);
    g.service->Refresh();
    CHECK(g.service->Games().empty());

    // the same folder again: what it had is known, though its own record is gone
    fs::remove(g.mod / kApprovedMarker);
    REQUIRE(g.service->AddFolder(g.install, nullptr, nullptr));
    REQUIRE(g.store.entries.size() == 1);
    CHECK_FALSE(g.store.entries[0].gone);
    CHECK(g.store.entries[0].mod_sha256 == had);
    g.list.Say(Withdrawn("22", "0b"));
    CHECK(g.service->Approval("test").taken_back);

    // uninstalled, and installed anew in another place, from a server that offers the older one
    REQUIRE(g.service->Remove("test"));
    const fs::path other = g.root / "other";
    fs::copy(g.install, other, fs::copy_options::recursive);
    fs::remove_all(other / "mods");
    REQUIRE(g.service->AddFolder(other, nullptr, nullptr));
    CHECK(g.store.entries.at(0).mod_version == "1.10.0");
    CHECK(g.store.entries.at(0).mod_sha256.empty());
    g.list.Say(k120);
    CHECK_FALSE(g.service->Approval("test").asset);
    CHECK(g.service->Plan("test").Empty());
    g.list.Say(k1100);
    CHECK(g.service->Plan("test").mod);

    // the folder replaced without a removal keeps it too
    REQUIRE(g.service->AddFolder(g.install, nullptr, nullptr));
    CHECK(g.store.entries.at(0).mod_version == "1.10.0");
    // a game that never had an approved mod leaves nothing behind
    g.store.entries.at(0).mod_version.clear(), g.store.entries.at(0).mod_sha256.clear();
    g.service->Refresh();
    REQUIRE(g.service->Remove("test"));
    CHECK(g.store.entries.empty());
}

TEST_CASE("approved mods: a file its author took down does not keep the game from starting") {
    Game g("approved-gone");
    g.list.Say(k120);
    g.downloads.fail = true;
    CHECK(g.SetUp().phase == SetupSnapshot::Phase::Failed);
    CHECK(g.service->Plan("test").Empty());
    CHECK(g.Now().ReadyToPlay());
    g.service->ChooseModRelease("test", *g.service->Approval("test").asset, ChosenBy::Player); // asked for again
    CHECK(g.service->Plan("test").install_mod);
}

TEST_CASE("approved mods: a copy the player put there is theirs until they ask for the approved one") {
    Game g("approved-own-copy");
    fs::create_directories(g.mod);
    std::ofstream(g.mod / "mod.json") << R"({"version":"0.1.0"})";
    g.list.Say(k120 + "," + Withdrawn("22", "0b"));
    CHECK(g.Now().facts.mod_sha256.empty());
    CHECK(g.service->Plan("test").Empty());
    CHECK_FALSE(g.service->Approval("test").taken_back);
    g.Play();
    CHECK(g.processes.WithMod());
    MakeZip(g.root / "mod.zip", {{"starblazermp/mod.json", "{}"}});
    g.service->ChooseModRelease("test", *g.service->Approval("test").asset, ChosenBy::Player);
    REQUIRE(g.SetUp().phase == SetupSnapshot::Phase::Done);
    CHECK(g.Now().facts.mod_version == "1.2.0");
}
