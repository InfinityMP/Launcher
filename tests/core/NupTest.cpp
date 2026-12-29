// The player's .nup files, joined or split as a game's setup wants them (NupPackage.h, NupLayout.h). The packages here are
// written by this file, from the format alone: what the launcher writes is read back by a reader that is not its own.
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameService.h"
#include "core/games/NupLayout.h"
#include "core/games/NupPackage.h"
#include "core/platform/Paths.h"
#include "core/system/Sha256.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

constexpr uint64_t kBase = 0x0400380020056000, kUpdate = 0x0400380020056800;

fs::path Root(const char *name) {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(root);
    fs::create_directories(root);
    return root;
}

template <class T> void Put(std::string &out, T v) { out.append(reinterpret_cast<const char *>(&v), sizeof v); }
template <class T> T Get(const std::string &in, uint64_t at) {
    T v;
    REQUIRE(at + sizeof v <= in.size());
    std::memcpy(&v, in.data() + at, sizeof v);
    return v;
}

struct TestTitle {
    uint64_t id;
    uint32_t version;
    std::map<std::string, std::string> files; // "romfs/a" -> its bytes
    std::string meta;
    bool operator==(const TestTitle &) const = default;
};

// A package as a dump may be: its folders one level deep, each file's data apart.
void Write(const fs::path &file, const std::vector<TestTitle> &titles) {
    struct Node {
        std::string name;
        std::vector<uint32_t> children;
    };
    std::vector<Node> folders;
    std::vector<std::pair<std::string, const std::string *>> files;
    std::vector<uint32_t> roots;
    std::vector<std::vector<std::pair<uint32_t, uint32_t>>> file_children; // folder, file
    std::vector<std::pair<uint32_t, uint32_t>> in_folder;
    for (const TestTitle &t : titles) {
        const auto root = static_cast<uint32_t>(folders.size());
        roots.push_back(root);
        folders.push_back({"", {}});
        std::map<std::string, uint32_t> subs;
        for (const auto &[path, bytes] : t.files) {
            const size_t slash = path.find('/');
            const std::string folder = path.substr(0, slash);
            if (!subs.contains(folder)) {
                subs[folder] = static_cast<uint32_t>(folders.size());
                folders[root].children.push_back(subs[folder]);
                folders.push_back({folder, {}});
            }
            in_folder.emplace_back(subs[folder], static_cast<uint32_t>(files.size()));
            files.emplace_back(path.substr(slash + 1), &bytes);
        }
    }
    const auto folder_count = static_cast<uint32_t>(folders.size());
    for (const auto &[folder, f] : in_folder) folders[folder].children.push_back(folder_count + f);
    std::string names, folder_records, lists, file_records, title_records, data, meta;
    const auto name = [&](std::string &to, const std::string &n) {
        Put(to, static_cast<uint32_t>(names.size())), Put(to, static_cast<uint32_t>(n.size()));
        names += n;
    };
    uint32_t listed = 0;
    for (const Node &f : folders) {
        name(folder_records, f.name);
        Put(folder_records, listed), Put(folder_records, static_cast<uint32_t>(f.children.size())), Put(folder_records, uint64_t{0});
        for (const uint32_t c : f.children) Put(lists, c), ++listed;
    }
    size_t name_bytes = names.size();
    for (const auto &[n, bytes] : files) name_bytes += n.size();
    const uint64_t names_at = 0x30 + titles.size() * 0x40 + folders.size() * 24 + files.size() * 80 + lists.size();
    const uint64_t table = (names_at + name_bytes + 15) / 16 * 16, begin = 0x80 + table;
    for (const auto &[n, bytes] : files) {
        name(file_records, n);
        Put(file_records, static_cast<uint64_t>(bytes->size())), Put(file_records, begin + data.size()), Put(file_records, static_cast<uint64_t>(bytes->size()));
        system::Sha256 hash;
        hash.Update(bytes->data(), bytes->size());
        const auto digest = hash.Final();
        file_records.append(reinterpret_cast<const char *>(digest.data()), 32);
        file_records.append(16, '\0');
        data += *bytes;
        data.resize((data.size() + 15) / 16 * 16, '\0');
    }
    for (size_t i = 0; i < titles.size(); ++i) {
        Put(title_records, titles[i].id), Put(title_records, roots[i]), Put(title_records, folder_count), Put(title_records, folder_count);
        Put(title_records, titles[i].version), Put(title_records, static_cast<uint32_t>(i)), Put(title_records, uint32_t{0});
        Put(title_records, begin + data.size() + meta.size()), Put(title_records, static_cast<uint64_t>(titles[i].meta.size()));
        title_records.resize((i + 1) * 0x40, '\0');
        meta += titles[i].meta;
    }
    std::string toc("TOC\1", 4);
    Put(toc, static_cast<uint32_t>(titles.size())), Put(toc, static_cast<uint64_t>(folders.size())), Put(toc, static_cast<uint64_t>(files.size()));
    Put(toc, names_at), Put(toc, static_cast<uint64_t>(names.size()));
    toc.resize(0x30, '\0');
    toc += title_records + folder_records + file_records + lists + names;
    toc.resize(table, '\0');
    std::string head("NUP\1", 4);
    Put(head, uint32_t{0x10080}), Put(head, uint32_t{0x80}), Put(head, uint32_t{0}), Put(head, table);
    system::Sha256 hash;
    hash.Update(toc.data(), toc.size());
    const auto digest = hash.Final();
    head.append(reinterpret_cast<const char *>(digest.data()), 32);
    Put(head, begin), Put(head, begin + data.size() + meta.size()), Put(head, static_cast<uint64_t>(titles.size()));
    head.resize(0x80, '\0');
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << head << toc << data << meta;
}

std::string Bytes(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The package's titles, read with nothing of the launcher's.
std::vector<TestTitle> ReadBack(const fs::path &file) {
    const std::string in = Bytes(file);
    REQUIRE(in.substr(0, 4) == std::string("NUP\1", 4));
    const uint64_t toc = Get<uint32_t>(in, 8), table = Get<uint64_t>(in, 0x10);
    system::Sha256 hash;
    hash.Update(in.data() + toc, table);
    const auto digest = hash.Final();
    CHECK(std::memcmp(digest.data(), in.data() + 0x18, 32) == 0);
    CHECK(Get<uint64_t>(in, 0x40) == in.size());
    const uint32_t titles = Get<uint32_t>(in, toc + 4);
    CHECK(Get<uint64_t>(in, 0x48) == titles);
    const uint64_t folders = Get<uint64_t>(in, toc + 8), files = Get<uint64_t>(in, toc + 16), names = toc + Get<uint64_t>(in, toc + 24);
    const uint64_t folder_at = toc + 0x30 + titles * 0x40, file_at = folder_at + folders * 24, lists = file_at + files * 80;
    const auto name = [&](uint64_t record) { return in.substr(names + Get<uint32_t>(in, record), Get<uint32_t>(in, record + 4)); };
    std::vector<TestTitle> out;
    for (uint32_t i = 0; i < titles; ++i) {
        const uint64_t r = toc + 0x30 + i * 0x40;
        TestTitle t{Get<uint64_t>(in, r), Get<uint32_t>(in, r + 20), {}, in.substr(Get<uint64_t>(in, r + 0x20), Get<uint64_t>(in, r + 0x28))};
        const auto walk = [&](auto &&self, uint32_t folder, const std::string &prefix) -> void {
            const uint32_t first = Get<uint32_t>(in, folder_at + folder * 24 + 8), count = Get<uint32_t>(in, folder_at + folder * 24 + 12);
            std::string last;
            for (uint32_t k = first; k < first + count; ++k) {
                const uint32_t child = Get<uint32_t>(in, lists + k * 4);
                const uint64_t record = child < folders ? folder_at + child * 24 : file_at + (child - folders) * 80;
                CHECK(name(record) > last); // in order, each once
                last = name(record);
                if (child < folders) self(self, child, prefix + last + "/");
                else t.files[prefix + last] = in.substr(Get<uint64_t>(in, record + 16), Get<uint64_t>(in, record + 24));
            }
        };
        walk(walk, Get<uint32_t>(in, r + 8), "");
        const uint32_t exefs = Get<uint32_t>(in, r + 12), romfs = Get<uint32_t>(in, r + 16);
        if (exefs < folders) CHECK(name(folder_at + exefs * 24) == "exefs");
        if (romfs < folders) CHECK(name(folder_at + romfs * 24) == "romfs");
        out.push_back(std::move(t));
    }
    return out;
}

TestTitle BaseGame() {
    std::string large(9u << 20, '\0'); // more than one piece of the launcher's reads
    for (size_t i = 0; i < large.size(); ++i) large[i] = static_cast<char>(i * 31 + i / 4096);
    return {kBase, 0, {{"exefs/main", "code 1.0"}, {"exefs/main.npdm", "npdm"}, {"romfs/empty", ""}, {"romfs/large", large}, {"romfs/same", "twice"}}, "META base"};
}
TestTitle Update(uint32_t version = 65536) {
    return {kUpdate, version, {{"exefs/main", "code " + std::to_string(version)}, {"romfs/new", "an update's"}, {"romfs/same", "twice"}, {"README.txt", "notes"}}, "META update"};
}
TestTitle Loose(const TestTitle &t) { // README.txt has no folder: Write() knows only files in one
    TestTitle out = t;
    out.files.erase("README.txt");
    return out;
}

NupCopy Stacked() { return {kBase, {{"game", {0, 65536}}}}; }
NupCopy Separate() { return {kBase, {{"game", {0}}, {"update", {65536}}}}; }

using Verdict = NupLook::Verdict;

} // namespace

TEST_CASE("nup: a base game and its update become one package that holds both whole, and split back into the same") {
    const fs::path root = Root("nup-join");
    const TestTitle base = BaseGame(), update = Loose(Update());
    const fs::path a = root / "Splatoon Raiders [0400380020056000][v0].nup", b = root / "Splatoon Raiders [0400380020056800][v65536].nup";
    Write(a, {base}), Write(b, {update});
    CHECK(ReadBack(a) == std::vector<TestTitle>{base}); // the test's own writer and reader agree
    const std::atomic<bool> go{false};

    const NupLook join = LookAtNups(Stacked(), {b, a}); // in any order
    REQUIRE(join.verdict == Verdict::Convert);
    CHECK_FALSE(join.work.splits);
    REQUIRE(join.work.outputs.size() == 1);
    const fs::path one = join.work.outputs[0].file;
    CHECK(platform::ToUtf8(one.filename()) == "Splatoon Raiders [0400380020056000][v65536].nup");
    CHECK(one.parent_path() == root);
    CHECK(join.given.at("game") == one);
    CHECK(join.work.replaced.size() == 2);
    CHECK(join.work.bytes == fs::file_size(a) + fs::file_size(b));
    NupFault fault;
    std::vector<NupProgress> told;
    REQUIRE_MESSAGE(MakeNup(one, join.work.outputs[0].titles, [&](const NupProgress &p) { told.push_back(p); }, go, &fault), fault.code, fault.detail);
    CHECK(ReadBack(one) == std::vector<TestTitle>{base, update});
    CHECK(fs::file_size(one) < fs::file_size(a) + fs::file_size(b)); // "twice" is there once
    for (const auto step : {NupProgress::Step::Write, NupProgress::Step::Check}) { // each told from its start to its end, never back
        std::vector<uint64_t> done;
        for (const NupProgress &p : told)
            if (p.step == step) {
                done.push_back(p.done);
                CHECK(p.done <= p.total);
            }
        REQUIRE(done.size() > 3);
        CHECK(done.front() == 0);
        CHECK(std::is_sorted(done.begin(), done.end()));
    }
    CHECK(told.back().done == told.back().total);

    CHECK(LookAtNups(Stacked(), {one}).verdict == Verdict::Ready); // as it is wanted now
    const NupLook split = LookAtNups(Separate(), {one});
    REQUIRE(split.verdict == Verdict::Convert);
    CHECK(split.work.splits);
    REQUIRE(split.work.outputs.size() == 2);
    CHECK(split.work.replaced == std::vector<fs::path>{one});
    CHECK(platform::ToUtf8(split.given.at("game").filename()) == "Splatoon Raiders [0400380020056000][v0] (2).nup"); // never over one that is there
    CHECK(platform::ToUtf8(split.given.at("update").filename()) == "Splatoon Raiders [0400380020056800][v65536] (2).nup");
    for (const NupOutput &o : split.work.outputs) REQUIRE(MakeNup(o.file, o.titles, {}, go, &fault));
    CHECK(ReadBack(split.given.at("game")) == std::vector<TestTitle>{base});
    CHECK(ReadBack(split.given.at("update")) == std::vector<TestTitle>{update});
}

TEST_CASE("nup: what the files are is said before anything is made") {
    const fs::path root = Root("nup-look");
    const fs::path base = root / "Game [v0].nup", update = root / "Game [v65536].nup", other_update = root / "Game [v131072].nup", stranger = root / "Else.nup",
                   both = root / "Both.nup", three = root / "Three.nup", none = root / "text.nup", cut = root / "cut.nup";
    Write(base, {{kBase, 0, {{"romfs/a", "a"}}, "m"}});
    Write(update, {{kUpdate, 65536, {{"romfs/b", "b"}}, "m"}});
    Write(other_update, {{kUpdate, 131072, {{"romfs/c", "c"}}, "m"}});
    Write(stranger, {{0x0400C3F00006E000, 0, {{"romfs/a", "a"}}, "m"}});
    Write(both, {{kBase, 0, {{"romfs/a", "a"}}, "m"}, {kUpdate, 65536, {{"romfs/b", "b"}}, "m"}});
    Write(three, {{kBase, 0, {{"romfs/a", "a"}}, "m"}, {kUpdate, 131072, {{"romfs/c", "c"}}, "m"}, {0x0400380020057000, 0, {{"romfs/dlc", "d"}}, "m"}});
    std::ofstream(none) << "not a package";
    const std::string whole = Bytes(base);
    std::ofstream(cut, std::ios::binary) << whole.substr(0, whole.size() - 1);

    CHECK(LookAtNups(Stacked(), {base}).verdict == Verdict::NeedsUpdate);
    CHECK(LookAtNups(Stacked(), {update}).verdict == Verdict::NeedsBase); // never an update alone
    CHECK(LookAtNups(Stacked(), {stranger}).verdict == Verdict::OtherGame);
    CHECK(LookAtNups(Stacked(), {base, stranger}).file == stranger);
    CHECK(LookAtNups(Stacked(), {none}).verdict == Verdict::Unreadable);
    CHECK(LookAtNups(Stacked(), {cut}).verdict == Verdict::Unreadable);
    CHECK(LookAtNups(Stacked(), {both}).verdict == Verdict::Ready);
    CHECK(LookAtNups(Stacked(), {base, both}).given.at("game") == both); // nothing to make: one of them has it all
    CHECK(LookAtNups(Stacked(), {base, base}).verdict == Verdict::NeedsUpdate); // the same file twice
    CHECK(LookAtNups(Separate(), {base, update}).verdict == Verdict::Ready);
    CHECK(LookAtNups(Separate(), {both, base, update}).verdict == Verdict::Ready);

    // another update, when the wanted one is not there
    const NupLook another = LookAtNups(Stacked(), {base, other_update});
    REQUIRE(another.verdict == Verdict::Convert);
    CHECK(another.work.outputs[0].titles[1].title.version == 131072);
    // the wanted one, when it is; the other's file is in nothing that is made, and stays
    const NupLook wanted = LookAtNups(Stacked(), {base, other_update, update});
    REQUIRE(wanted.verdict == Verdict::Convert);
    CHECK(wanted.work.outputs[0].titles[1].title.version == 65536);
    CHECK(wanted.work.replaced == std::vector<fs::path>{base, update});
    // a package with something else in it as well goes only when that is kept too
    const NupLook partly = LookAtNups(Stacked(), {three, update});
    REQUIRE(partly.verdict == Verdict::Convert);
    CHECK(partly.work.replaced == std::vector<fs::path>{update});
    const NupLook all = LookAtNups(Separate(), {three});
    REQUIRE(all.verdict == Verdict::Convert);
    CHECK(all.work.outputs.size() == 3);
    CHECK(all.work.replaced == std::vector<fs::path>{three});
}

TEST_CASE("nup: one that is cancelled, or made of a damaged file, leaves nothing behind") {
    const fs::path root = Root("nup-undone");
    const fs::path base = root / "Game [v0].nup", update = root / "Game [v65536].nup", out = root / "new.nup";
    Write(base, {BaseGame()}), Write(update, {Loose(Update())});
    const auto titles = LookAtNups(Stacked(), {base, update}).work.outputs.at(0).titles;
    NupFault fault;
    std::atomic<bool> stop{false};
    for (const auto at : {NupProgress::Step::Write, NupProgress::Step::Check}) {
        stop = false;
        CHECK_FALSE(MakeNup(out, titles, [&](const NupProgress &p) { stop = stop || (p.step == at && p.done > 0); }, stop, &fault));
        CHECK(fault.code == "cancelled");
        CHECK(std::distance(fs::directory_iterator(root), fs::directory_iterator()) == 2);
    }
    // what was written is not what it was made of
    stop = false;
    bool spoilt = false;
    CHECK_FALSE(MakeNup(out, titles, [&](const NupProgress &p) {
        if (p.step != NupProgress::Step::Check || spoilt) return;
        spoilt = true;
        fs::path part = out;
        part += ".part";
        std::fstream f(part, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(static_cast<std::streamoff>(fs::file_size(part) / 2));
        f.put('!');
    }, stop, &fault));
    CHECK(fault.code == "nup-check");
    CHECK_FALSE(fs::exists(out));
    // a table that is not the one its header was written for, and one that points out of the file, in circles or nowhere
    const std::string good = Bytes(update);
    const uint64_t table = Get<uint64_t>(good, 0x10);
    for (size_t at = 0x80; at < 0x80 + 0x30 + 0x40 + 3 * 24 + 80; ++at)
        for (const bool signed_too : {false, true}) {
            std::string bad = good;
            bad[at] = static_cast<char>(bad[at] ^ 0x7F);
            if (signed_too) {
                system::Sha256 hash;
                hash.Update(bad.data() + 0x80, table);
                const auto digest = hash.Final();
                std::memcpy(bad.data() + 0x18, digest.data(), 32);
            }
            std::ofstream(root / "bad.nup", std::ios::binary | std::ios::trunc) << bad;
            const auto listed = ListNup(root / "bad.nup");
            if (!listed) continue;
            std::vector<NupPick> picks;
            for (const NupTitle &t : *listed) picks.push_back({root / "bad.nup", t});
            const bool made = MakeNup(out, picks, {}, stop, &fault);
            if (!signed_too) CHECK_FALSE(made);
            if (made) fs::remove(out); // a name or a number that means nothing to the format
            else CHECK_FALSE(fault.code.empty());
            CHECK_FALSE(fs::exists(out));
        }
}

namespace {

class MemoryStore final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override { return entries = list, true; }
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
// The recomp's setup: what it was given, and whether it was there.
class Prepare final : public system::IProcessLauncher {
  public:
    fs::path install;
    system::ProcessSpec last;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &spec, LineHandler, std::string *) override {
        class Ended final : public system::IProcess {
            int64_t Pid() const override { return 1; }
            std::optional<int> ExitCode() override { return 0; }
            std::optional<int> Wait(int) override { return 0; }
            void Stop(bool) override {}
        };
        last = spec;
        std::ofstream(install / "built") << "x";
        return std::make_unique<Ended>();
    }
};

} // namespace

TEST_CASE("nup: a setup joins the player's files first, is given the new one, and only then do the old ones go") {
    const fs::path root = Root("nup-setup"), files = root / "files";
    const fs::path base = files / "Raiders [v0].nup", update = files / "Raiders [v65536].nup";
    Write(base, {BaseGame()}), Write(update, {Loose(Update())});
#if defined(_WIN32)
    const std::string exe = ".exe";
#else
    const std::string exe; // a Windows program would need Proton here
#endif
    const std::string manifest = R"({"format":1,"name":"T","repo":"t/recomp","inputs":[{"id":"game","label":"x","formats":[{"type":"file","extensions":["nup"]}]}],
        "start":{"program":["game)" + exe + R"("]},"prepare":{"program":["prepare)" + exe + R"("],"args":["--nup={input:game}"],"done":["{install}/built"]}})";
    const std::string build = R"([{"repo":"t/recomp","tag":"v1","name":"t.zip","size":1,"sha256":")" + std::string(64, '1') + R"("}])"; // for either system
    const BuiltInCatalog catalog(std::vector<GameFiles>{{manifest, R"({"id":"test","name":"Test","repo":"t/recomp","packages":{"windows-x64":)" + build + R"(,"linux-x64":)" + build + R"(},"nup_copy":{"title_id":"0400380020056000","inputs":{"game":[0,65536]}}})"}});
    REQUIRE(catalog.Find("test"));
    MemoryStore store;
    LibraryEntry e;
    e.game_id = "test", e.install = root / "test";
    fs::create_directories(e.install);
    for (const char *f : {"game", "prepare"}) std::ofstream(e.install / (f + exe)) << "x";
    store.entries.push_back(e);
    GameLibrary library(catalog, store, root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    Prepare processes;
    processes.install = e.install;
    GameService service(library, probe, downloads, processes, root / "data");
    REQUIRE(service.Plan("test").needs_copy);
    std::string error;
    CHECK_FALSE(service.StartSetup("test", base, {}, false, &error));
    CHECK(error == "nup-update");
    CHECK_FALSE(service.StartSetup("test", update, {}, false, &error));
    CHECK(error == "nup-base");
    CHECK((fs::exists(base) && fs::exists(update)));

    REQUIRE_MESSAGE(service.StartSetup("test", base, {{kNupMore, update}}, false, &error), error);
    std::vector<double> overall;
    SetupSnapshot s;
    for (int i = 0; i < 3000; ++i) {
        s = service.Setup();
        overall.push_back(s.overall);
        if (s.phase != SetupSnapshot::Phase::Running) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE_MESSAGE(s.phase == SetupSnapshot::Phase::Done, s.error_code, " ", s.error);
    CHECK(std::is_sorted(overall.begin(), overall.end()));
    const fs::path one = files / "Raiders [0400380020056000][v65536].nup";
    CHECK(ReadBack(one).size() == 2);
    CHECK_FALSE(fs::exists(base));
    CHECK_FALSE(fs::exists(update));
    CHECK(processes.last.args == std::vector<std::string>{"--nup=" + platform::ToUtf8(one)});
    CHECK(store.entries.front().copy == one); // the next build takes it as it is
    CHECK(store.entries.front().inputs.empty());
}
