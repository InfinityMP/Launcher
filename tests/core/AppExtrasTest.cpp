#include <doctest/doctest.h>

#include <fstream>
#include <map>

#include <miniz.h>

#include "core/games/AppExtras.h"
#include "core/games/AppFiles.h"
#include "core/system/Sha256.h"

using namespace infinity::core;
using namespace infinity::core::games;
namespace fs = std::filesystem;

namespace {

const std::string kHash(64, 'a');

std::string App(const std::string &crossplay, const std::string &tools) {
    return R"({"format":1,"apps":[{"app":"kartmp","new":true,"crossplay":[)" + crossplay + R"(],"tools":[)" + tools + "]}]}";
}

std::string Ps5(const std::string &system, const std::string &more) {
    return R"({"system":")" + system + R"(","repo":"InfinityMP/kart","tag":"ps5-v1","name":"Setup.exe")" + more + "}";
}

class Downloads final : public system::IDownloader {
  public:
    std::map<std::string, std::string> files; // by url
    std::vector<system::DownloadRequest> asked;
    system::DownloadResult Download(const system::DownloadRequest &request, const ProgressHandler &, const std::atomic<bool> &) override {
        asked.push_back(request);
        system::DownloadResult r;
        const auto it = files.find(request.url);
        r.status = it == files.end() ? system::DownloadResult::Status::HttpError : system::DownloadResult::Status::Done;
        if (it == files.end()) r.http_status = 404, r.error = "HTTP 404";
        else std::ofstream(request.destination, std::ios::binary) << it->second;
        return r;
    }
};

std::string Read(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

TEST_CASE("app extras: the consoles; what is not known is left out one by one") {
    const std::string sum = R"(,"size":5,"sha256":")" + kHash + "\"";
    const auto apps = ParseExtras(App(R"({"platform":"switch"},{"platform":"xbox"},{"platform":"ps5","files":[)" + Ps5("windows-x64", sum) + "," + Ps5("haiku", sum) + "," +
                                          Ps5("linux-x64", "") + "]}", ""));
    REQUIRE((apps && apps->contains("kartmp")));
    const AppExtras &e = apps->at("kartmp");
    CHECK((e.on_switch && e.CrossPlay() && e.on_ps5.size() == 1));
    REQUIRE(e.Ps5Program(Platform::WindowsX64));
    CHECK(e.Ps5Program(Platform::WindowsX64)->Url() == "https://github.com/InfinityMP/kart/releases/download/ps5-v1/Setup.exe");
    CHECK_FALSE(e.Ps5Program(Platform::LinuxX64)); // without its size and hash: not that one
    CHECK(ParseExtras(App(R"({"platform":"xbox"})", ""))->empty());
    CHECK(ParseExtras(R"({"format":1,"apps":[]})")->empty());
    CHECK(ParseExtras(R"({"format":1,"apps":[{"app":"../x","crossplay":[{"platform":"switch"}]}]})")->empty());
    CHECK_FALSE(ParseExtras(R"({"format":2,"apps":[]})"));
}

TEST_CASE("app extras: the network's own sample (tests/fixtures/extras.json)") {
    const auto apps = ParseExtras(Read(fs::path(INFINITY_FIXTURES) / "extras.json"));
    REQUIRE((apps && apps->size() == 4));
    CHECK((apps->at("moonwalker").on_switch && apps->at("moonwalker").on_ps5.empty()));
    const AppExtras &racer = apps->at("spaceracer");
    CHECK((racer.on_switch && racer.Ps5Program(Platform::WindowsX64) && racer.Ps5Program(Platform::LinuxX64)));
    REQUIRE(racer.tools.size() == 2);
    CHECK((racer.tools[0].file.name == "spaceracer-garage-1.4.0.apk" && racer.tools[0].icon == "phone" && racer.tools[1].url == "https://example.com/spaceracer/maps"));
    CHECK((racer.tools[0].file.sha256.empty() && !racer.Ps5Program(Platform::WindowsX64)->sha256.empty())); // a tool is not held to its hash
    CHECK_FALSE(apps->at("starblazer").Ps5Program(Platform::LinuxX64));
    CHECK((!apps->at("windrunner").CrossPlay() && apps->at("windrunner").tools.size() == 1));
}

TEST_CASE("app extras: a tool is a file or a page, never both or neither") {
    const auto tools = [](const std::string &list) {
        const auto apps = ParseExtras(App("", list));
        return apps && apps->contains("kartmp") ? apps->at("kartmp").tools : std::vector<AppTool>{};
    };
    const std::string file = R"("file":{"repo":"a/b","tag":"v1","name":"My.Tool.zip"})";
    const auto two = tools(R"({"id":"maps","name":"Maps","about":"All of them","icon":"map","url":"https://example.com/m?x=1"},{"id":"edit","name":"Editor",)" + file + "}");
    REQUIRE(two.size() == 2);
    CHECK((two[0].url == "https://example.com/m?x=1" && two[0].icon == "map" && two[0].about == "All of them"));
    CHECK((two[1].url.empty() && two[1].file.name == "My.Tool.zip"));
    CHECK(tools(R"({"id":"x","name":"X","url":"https://a.b",)" + file + "}").empty());
    CHECK(tools(R"({"id":"x","name":"X"})").empty());
    CHECK(tools(R"({"id":"x","name":"","url":"https://a.b"})").empty());
    CHECK(tools(R"({"id":"../x","name":"X","url":"https://a.b"})").empty());
    for (const char *url : {"http://a.b", "file:///c:/x.exe", "javascript:1", "https://", "https://a.b/ x"})
        CHECK(tools(R"({"id":"x","name":"X","url":")" + std::string(url) + "\"}").empty());
    for (const char *name : {"../x.exe", "a/b.exe", "..", ".x", "a b.exe"})
        CHECK(tools(R"({"id":"x","name":"X","file":{"repo":"a/b","tag":"v1","name":")" + std::string(name) + "\"}}").empty());
    CHECK(tools(R"({"id":"x","name":"X","url":"https://a.b"},{"id":"x","name":"Y","url":"https://a.b"})").size() == 1);
}

TEST_CASE("app files: the program of an archive is the one nearest its top, then the largest") {
    const auto entry = [](const char *name, uint64_t size) {
        system::ArchiveEntry e;
        e.name = name, e.size = size;
        return e;
    };
    const std::vector<system::ArchiveEntry> all = {entry("t/uninstall.exe", 5), entry("t/Tool.EXE", 50), entry("t/bin/big.exe", 900), entry("t/Tool.AppImage", 7), entry("t/read.me", 1)};
    CHECK(ProgramIn(all, Platform::WindowsX64) == "t/Tool.EXE");
    CHECK(ProgramIn(all, Platform::LinuxX64) == "t/Tool.AppImage");
    CHECK(ProgramIn({all[4]}, Platform::WindowsX64).empty());
}

TEST_CASE("app files: an archive is unpacked, its program found, and a newer one goes over it") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "app-files-zip";
    fs::remove_all(root);
    fs::create_directories(root);
    const auto zip = [&](const std::map<std::string, std::string> &entries) {
        const fs::path at = root / "made.zip";
        fs::remove(at);
        mz_zip_archive a{};
        REQUIRE(mz_zip_writer_init_file(&a, at.string().c_str(), 0));
        for (const auto &[name, data] : entries) REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
        REQUIRE(mz_zip_writer_finalize_archive(&a));
        mz_zip_writer_end(&a);
        return Read(at);
    };
    Downloads net;
    AppFile v1{"kartmp", "tool-edit", {}}, v2;
    v1.file.repo = "a/b", v1.file.tag = "v1", v1.file.name = "edit.zip", v2 = v1, v2.file.tag = "v2";
    net.files[v1.file.Url()] = zip({{"Edit/Edit.exe", "one"}, {"Edit/Edit.AppImage", "one"}, {"Edit/data/x.txt", "x"}});
    net.files[v2.file.Url()] = zip({{"Edit/Edit.exe", "two"}, {"Edit/Edit.AppImage", "two"}});
    for (const auto &[system, program] : {std::pair(Platform::WindowsX64, "Edit.exe"), std::pair(Platform::LinuxX64, "Edit.AppImage")}) {
        AppFiles files(net, root / std::string(PlatformName(system)), system, [](const fs::path &) { return true; });
        REQUIRE(files.Fetch(v1));
        files.Wait();
        const AppFileHere here = files.Here(v1);
        CHECK((here.latest && here.program == here.folder / "Edit" / program && Read(here.program) == "one"));
        CHECK_FALSE(fs::exists(here.folder / "edit.zip")); // the archive itself is not kept
        std::ofstream(here.folder / "Edit" / "mine.cfg") << "mine";
        REQUIRE(files.Fetch(v2));
        files.Wait();
        CHECK((files.Here(v2).latest && Read(here.program) == "two" && Read(here.folder / "Edit" / "mine.cfg") == "mine"));
    }
    fs::remove_all(root);
}

TEST_CASE("app files: downloaded, started, replaced by a newer version") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "app-files";
    fs::remove_all(root);
    Downloads net;
    std::vector<fs::path> started;
    AppFile v1{"kartmp", "tool-edit", {}}, v2;
    v1.file.repo = "a/b", v1.file.tag = "v1", v1.file.name = "Edit-1.exe";
    v2 = v1, v2.file.tag = "v2", v2.file.name = "Edit-2.exe";
    net.files[v1.file.Url()] = "one", net.files[v2.file.Url()] = "two";
    {
        AppFiles files(net, root, Platform::WindowsX64, [&](const fs::path &p) { return started.push_back(p), true; });
        CHECK_FALSE(files.Here(v1).here);
        CHECK_FALSE(files.Run(v1));
        REQUIRE(files.Fetch(v1));
        files.Wait();
        CHECK(files.Snapshot().phase == AppFilesSnapshot::Phase::Ready);
        CHECK((net.asked[0].expected_sha256.empty() && !net.asked[0].expected_size)); // a tool is taken as it comes
        CHECK((files.Here(v1).latest && files.Here(v2).here && !files.Here(v2).latest));
        CHECK((files.Run(v1) && started.size() == 1 && Read(started[0]) == "one"));
        std::ofstream(files.Here(v1).folder / "settings.ini") << "mine";
    }
    AppFiles files(net, root, Platform::WindowsX64, [&](const fs::path &p) { return started.push_back(p), true; }); // the next start
    REQUIRE(files.Here(v1).latest);
    REQUIRE(files.Fetch(v2));
    files.Wait();
    CHECK((files.Here(v2).latest && Read(files.Here(v2).program) == "two"));
    CHECK(Read(files.Here(v2).folder / "settings.ini") == "mine");
    CHECK_FALSE(fs::exists(files.Here(v2).folder / "Edit-1.exe"));

    AppFile gone = v2; // one that does not come leaves what is there
    gone.file.tag = "v3";
    REQUIRE(files.Fetch(gone));
    files.Wait();
    CHECK((files.Snapshot().phase == AppFilesSnapshot::Phase::Failed && files.Snapshot().About(gone) && !files.Snapshot().error.empty()));
    CHECK(files.Here(v2).latest);

    AppFile ps5{"kartmp", "ps5", v1.file}; // a console's program is held to its hash
    ps5.file.size = 3, ps5.file.sha256 = kHash;
    REQUIRE(files.Fetch(ps5));
    files.Wait();
    CHECK((net.asked.back().expected_sha256 == kHash && net.asked.back().expected_size == 3));

    fs::remove(files.Here(v2).program); // deleted by hand: it can be had again
    CHECK_FALSE(files.Run(v2));
    CHECK_FALSE(files.Here(v2).here);
    fs::remove_all(root);
}