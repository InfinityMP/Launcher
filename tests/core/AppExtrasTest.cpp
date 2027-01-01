#include <doctest/doctest.h>

#include <fstream>
#include <map>

#include <miniz.h>

#include "core/games/AppExtras.h"
#include "core/games/AppFiles.h"
#include "core/games/InstallInspector.h"

using namespace infinity::core;
using namespace infinity::core::games;
namespace fs = std::filesystem;

namespace {

std::string App(const std::string &crossplay, const std::string &tools) {
    return R"({"format":1,"apps":[{"app":"kartmp","new":true,"crossplay":[)" + crossplay + R"(],"tools":[)" + tools + "]}]}";
}

std::string File(const std::string &system, const std::string &name) {
    return R"({"system":")" + system + R"(","repo":"a/kart","name":")" + name + "\"}";
}

// GitHub: each repository's latest release, and what its files hold.
class Hub final : public system::IDownloader {
  public:
    struct Latest {
        std::string tag;
        std::map<std::string, std::string> files;
    };
    std::map<std::string, Latest> repos;
    std::vector<system::DownloadRequest> asked;
    std::string sha256; // what it says each file is; "": nothing

    update::LatestReleases::SourceFor Releases() {
        return [this](const std::string &repo) { return std::make_unique<Source>(*this, repo); };
    }
    system::DownloadResult Download(const system::DownloadRequest &request, const ProgressHandler &, const std::atomic<bool> &) override {
        asked.push_back(request);
        system::DownloadResult r;
        r.status = system::DownloadResult::Status::HttpError, r.http_status = 404, r.error = "HTTP 404";
        for (const auto &[repo, latest] : repos)
            for (const auto &[name, data] : latest.files)
                if (request.url == "https://github.com/" + repo + "/releases/download/" + latest.tag + "/" + name) {
                    std::ofstream(request.destination, std::ios::binary) << data;
                    r = {}, r.status = system::DownloadResult::Status::Done;
                }
        return r;
    }

  private:
    class Source final : public update::IReleaseSource {
      public:
        Source(Hub &hub, std::string repo) : hub_(hub), repo_(std::move(repo)) {}
        std::optional<update::Release> Latest() override {
            const auto it = hub_.repos.find(repo_);
            if (it == hub_.repos.end()) return std::nullopt;
            update::Release r;
            r.tag = it->second.tag;
            for (const auto &[name, data] : it->second.files) r.assets.push_back({name, "", data.size(), hub_.sha256});
            return r;
        }

      private:
        Hub &hub_;
        std::string repo_;
    };
};

std::string Read(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string Zip(const fs::path &at, const std::map<std::string, std::string> &entries) {
    fs::remove(at);
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, at.string().c_str(), 0));
    for (const auto &[name, data] : entries) REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
    return Read(at);
}

} // namespace

TEST_CASE("app extras: the consoles; what is not known is left out one by one") {
    const auto apps = ParseExtras(App(R"({"platform":"switch"},{"platform":"xbox"},{"platform":"ps5","files":[)" + File("windows-x64", "PS5-Setup.exe") + "," + File("haiku", "x") + "," +
                                          File("windows-x64", "second.exe") + "]}", ""));
    REQUIRE((apps && apps->contains("kartmp")));
    const AppExtras &e = apps->at("kartmp");
    CHECK((e.on_switch && e.CrossPlay() && e.on_ps5.size() == 1));
    REQUIRE(FileFor(e.on_ps5, Platform::WindowsX64));
    CHECK((FileFor(e.on_ps5, Platform::WindowsX64)->repo == "a/kart" && FileFor(e.on_ps5, Platform::WindowsX64)->name == "PS5-Setup.exe"));
    CHECK_FALSE(FileFor(e.on_ps5, Platform::LinuxX64));
    CHECK(ParseExtras(App(R"({"platform":"xbox"})", ""))->empty());
    CHECK(ParseExtras(R"({"format":1,"apps":[]})")->empty());
    CHECK(ParseExtras(R"({"format":1,"apps":[{"app":"../x","crossplay":[{"platform":"switch"}]}]})")->empty());
    CHECK_FALSE(ParseExtras(R"({"format":2,"apps":[]})"));
}

TEST_CASE("app extras: a console whose players only meet each other is there, and is no cross-play") {
    const auto read = [](const std::string &more) { return ParseExtras(R"({"format":1,"apps":[{"app":"kartmp",)" + more + "}]}"); };
    auto apps = read(R"("crossplay":[],"tools":[],"apart":[{"platform":"switch"},{"platform":"xbox"}])");
    REQUIRE((apps && apps->contains("kartmp")));
    CHECK((apps->at("kartmp").switch_apart && apps->at("kartmp").Consoles()));
    CHECK_FALSE((apps->at("kartmp").CrossPlay() || apps->at("kartmp").on_switch));
    apps = read(R"("crossplay":[{"platform":"switch"}],"apart":[{"platform":"switch"}])"); // it meets the others after all
    CHECK((apps->at("kartmp").on_switch && !apps->at("kartmp").switch_apart));
    CHECK(read(R"("apart":[{"platform":"xbox"}])")->empty());
    CHECK(read(R"("apart":"switch")")->empty());
}

TEST_CASE("app extras: the network's own sample (tests/fixtures/extras.json)") {
    const auto apps = ParseExtras(Read(fs::path(INFINITY_FIXTURES) / "extras.json"));
    REQUIRE((apps && apps->size() == 4));
    CHECK((apps->at("moonwalker").on_switch && apps->at("moonwalker").on_ps5.empty()));
    const AppExtras &racer = apps->at("spaceracer");
    CHECK((racer.on_switch && FileFor(racer.on_ps5, Platform::WindowsX64) && FileFor(racer.on_ps5, Platform::LinuxX64)));
    REQUIRE(racer.tools.size() == 2);
    CHECK((racer.tools[0].icon == "phone" && racer.tools[0].files.size() == 1 && racer.tools[1].url == "https://example.com/spaceracer/maps"));
    CHECK_FALSE(FileFor(apps->at("starblazer").on_ps5, Platform::LinuxX64));
    REQUIRE((!apps->at("windrunner").CrossPlay() && apps->at("windrunner").tools.size() == 3));
    CHECK((!racer.tools[0].files[0].program && racer.on_ps5[0].program));
    const std::vector<ListedFile> &editor = apps->at("windrunner").tools[0].files; // a program, for both
    REQUIRE((FileFor(editor, Platform::WindowsX64) && FileFor(editor, Platform::LinuxX64)));
    CHECK((FileFor(editor, Platform::WindowsX64)->program && FileFor(editor, Platform::LinuxX64)->program));
    using In = ListedFile::In;
    const std::vector<ListedFile> &viewer = apps->at("windrunner").tools[1].files, &paint = apps->at("windrunner").tools[2].files; // came with the game
    REQUIRE((viewer.size() == 2 && paint.size() == 2));
    CHECK((FileFor(viewer, Platform::WindowsX64)->in == In::Recomp && FileFor(viewer, Platform::WindowsX64)->name == "tools/Replay Viewer.exe"));
    CHECK((FileFor(viewer, Platform::LinuxX64)->in == In::Mod && FileFor(viewer, Platform::LinuxX64)->name == "bin/replay-viewer"));
    CHECK((FileFor(paint, Platform::WindowsX64)->in == In::Recomp && FileFor(paint, Platform::LinuxX64)->in == In::Release)); // each its own way
}

TEST_CASE("app extras: a tool is a page, or a file for each system") {
    const auto tools = [](const std::string &list) {
        const auto apps = ParseExtras(App("", list));
        return apps && apps->contains("kartmp") ? apps->at("kartmp") : AppExtras{};
    };
    const std::string files = R"("files":[)" + File("windows-x64", "Edit.exe") + "," + File("linux-x64", "Edit.AppImage") + "]";
    const AppExtras two = tools(R"({"id":"maps","name":"Maps","about":"All of them","icon":"map","url":"https://example.com/m?x=1"},{"id":"edit","name":"Editor",)" + files + "}");
    REQUIRE(two.tools.size() == 2);
    CHECK((two.tools[0].url == "https://example.com/m?x=1" && two.tools[0].icon == "map" && two.tools[0].about == "All of them"));
    CHECK(FileFor(two.tools[1].files, Platform::WindowsX64)->name == "Edit.exe");
    CHECK((FileFor(two.tools[1].files, Platform::LinuxX64)->name == "Edit.AppImage" && FileFor(two.tools[1].files, Platform::LinuxX64)->program));
    // only for Windows: not shown elsewhere; one for any system is
    const AppExtras some = tools(R"({"id":"w","name":"W","files":[)" + File("windows-x64", "w.exe") + R"(]},{"id":"any","name":"Any","file":{"repo":"a/b","name":".apk"}})");
    CHECK((some.ToolsFor(Platform::WindowsX64).size() == 2 && some.ToolsFor(Platform::LinuxX64).size() == 1 && some.ToolsFor(Platform::LinuxX64)[0].id == "any"));
    CHECK_FALSE(some.tools[1].files[0].program); // "file": anything but a program

    CHECK(tools(R"({"id":"x","name":"X","url":"https://a.b",)" + files + "}").tools.empty()); // both
    CHECK(tools(R"({"id":"x","name":"X"})").tools.empty());                                   // neither
    CHECK(tools(R"({"id":"x","name":"","url":"https://a.b"})").tools.empty());
    CHECK(tools(R"({"id":"../x","name":"X","url":"https://a.b"})").tools.empty());
    for (const char *url : {"http://a.b", "file:///c:/x.exe", "javascript:1", "https://", "https://a.b/ x"})
        CHECK(tools(R"({"id":"x","name":"X","url":")" + std::string(url) + "\"}").tools.empty());
    for (const char *name : {"", "../x.exe", "a/b.exe", "a b.exe"})
        CHECK(tools(R"({"id":"x","name":"X","file":{"repo":"a/b","name":")" + std::string(name) + "\"}}").tools.empty());
    CHECK(tools(R"({"id":"x","name":"X","url":"https://a.b"},{"id":"x","name":"Y","url":"https://a.b"})").tools.size() == 1);
}

TEST_CASE("app extras: a tool that came with the game, in the recomp's folder or the mod's") {
    const auto tool = [](const std::string &files) {
        const auto apps = ParseExtras(App("", R"({"id":"x","name":"X","files":[)" + files + "]}"));
        return apps && apps->contains("kartmp") ? apps->at("kartmp").tools[0].files : std::vector<ListedFile>{};
    };
    const auto in = [](const std::string &system, const std::string &folder, const std::string &path) {
        return R"({"system":")" + system + R"(","in":")" + folder + R"(","path":")" + path + "\"}";
    };
    const auto files = tool(in("windows-x64", "mod", "tools/My Editor.exe") + "," + in("linux-x64", "recomp", "editor"));
    REQUIRE(files.size() == 2);
    CHECK((files[0].in == ListedFile::In::Mod && files[0].name == "tools/My Editor.exe" && files[0].program && files[1].in == ListedFile::In::Recomp));
    CHECK(tool(in("windows-x64", "mod", "a.exe") + "," + File("linux-x64", "a.AppImage")).size() == 2); // each system its own way
    for (const char *path : {"", "../a.exe", "a/../../b.exe", "/a.exe", "C:/a.exe", "a\\\\b.exe", "tools/", "a.bat"}) CHECK(tool(in("windows-x64", "mod", path)).empty());
    CHECK((tool(in("windows-x64", "windows", "a.exe")).empty() && tool(in("", "mod", "a.exe")).empty()));
    CHECK(ParseExtras(App(R"({"platform":"ps5","files":[)" + in("windows-x64", "mod", "a.exe") + "]}", ""))->empty()); // Launch is the latest release's

    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "inside";
    fs::remove_all(root);
    GameDescriptor game;
    InstallFacts facts;
    facts.game = &game, facts.install = root / "game", facts.paths.mods = root / "elsewhere"; // a player's own mods folder
    const auto put = [](const fs::path &p) { fs::create_directories(p.parent_path()), std::ofstream(p) << "x"; };
    CHECK(InsideOf(facts, files[1]).empty()); // not installed
    put(root / "game" / "editor");
    CHECK(InsideOf(facts, files[1]) == root / "game" / "editor");
    put(root / "elsewhere" / "kart" / "tools" / "My Editor.exe");
    CHECK(InsideOf(facts, files[0]).empty()); // a game without a mod
    game.infinity.mod.emplace().id = "kart";
    CHECK(InsideOf(facts, files[0]).empty()); // its mod not installed
    facts.mod_installed = true;
    CHECK(InsideOf(facts, files[0]) == root / "elsewhere" / "kart" / "tools" / "My Editor.exe");

    Hub hub;
    fs::path ran;
    AppFiles apps(hub, hub.Releases(), root / "tools", Platform::WindowsX64, [&](const fs::path &p) { return ran = p, true; });
    CHECK((apps.RunAt(InsideOf(facts, files[0])) && ran.filename() == "My Editor.exe" && hub.asked.empty()));
    CHECK_FALSE(apps.RunAt(root / "game" / "gone.exe"));
    fs::remove_all(root);
}

TEST_CASE("app files: the file of a release with the name listed in its own") {
    update::Release r;
    for (const char *name : {"Kart-PS5-Setup-1.2.exe.sha256", "Kart-PS5-Setup-1.2.exe", "Kart-1.2.AppImage", "kart.zip"}) r.assets.push_back({name, "", 1, ""});
    CHECK(FileWith(r, "PS5-Setup")->name == "Kart-PS5-Setup-1.2.exe");
    CHECK(FileWith(r, ".appimage")->name == "Kart-1.2.AppImage");
    CHECK(FileWith(r, "kart.zip")->name == "kart.zip");
    CHECK_FALSE(FileWith(r, "Editor"));
    CHECK(FileWith(r, "kart-")->name == "Kart-1.2.AppImage");
    CHECK(FileWith(r, "kart-", Platform::WindowsX64)->name == "Kart-PS5-Setup-1.2.exe"); // though the other name is shorter
    CHECK(FileWith(r, "kart-", Platform::LinuxX64)->name == "Kart-1.2.AppImage");
    CHECK(FileWith(r, "kart.", Platform::WindowsX64)->name == "kart.zip");
    CHECK_FALSE(FileWith(r, ".appimage", Platform::WindowsX64));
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

TEST_CASE("app files: an archive is unpacked, its program found, and the next one goes over it") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "app-files-zip";
    fs::remove_all(root);
    fs::create_directories(root);
    const std::string one = Zip(root / "made.zip", {{"Edit/Edit.exe", "one"}, {"Edit/Edit.AppImage", "one"}, {"Edit/data/x.txt", "x"}});
    const std::string two = Zip(root / "made.zip", {{"Edit/Edit.exe", "two"}, {"Edit/Edit.AppImage", "two"}});
    const AppFile f{"kartmp", "tool-edit", "a/b", "edit", true};
    for (const auto &[system, program] : {std::pair(Platform::WindowsX64, "Edit.exe"), std::pair(Platform::LinuxX64, "Edit.AppImage")}) {
        Hub hub;
        hub.repos["a/b"] = {"v1", {{"edit-1.zip", one}}};
        AppFiles files(hub, hub.Releases(), root / std::string(PlatformName(system)), system, [](const fs::path &) { return true; });
        REQUIRE(files.Fetch(f));
        files.Wait();
        const AppFileHere here = files.Here(f);
        CHECK((here.here && here.program == here.folder / "Edit" / program && Read(here.program) == "one"));
        CHECK_FALSE(fs::exists(here.folder / "edit-1.zip")); // the archive itself is not kept
        std::ofstream(here.folder / "Edit" / "mine.cfg") << "mine";
        hub.repos["a/b"] = {"v2", {{"edit-2.zip", two}}};
        REQUIRE(files.Fetch(f));
        files.Wait();
        CHECK((Read(here.program) == "two" && Read(here.folder / "Edit" / "mine.cfg") == "mine"));

        AppFile data = f; // not a program: kept as it came, nothing to start
        data.id = "tool-data", data.program = false;
        REQUIRE(files.Fetch(data));
        files.Wait();
        CHECK((files.Here(data).here && files.Here(data).program.empty() && Read(files.Here(data).folder / "edit-2.zip") == two));
    }
    fs::remove_all(root);
}

TEST_CASE("app files: the latest release's, taken as it is, and what it does to itself stays") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "app-files";
    fs::remove_all(root);
    Hub hub;
    std::vector<fs::path> started;
    const auto start = [&](const fs::path &p) { return started.push_back(p), true; };
    const AppFile f{"kartmp", "tool-edit", "a/b", "Edit", true};
    hub.repos["a/b"] = {"v1", {{"Edit-1.exe", "one"}, {"notes.txt", "x"}}};
    {
        AppFiles files(hub, hub.Releases(), root, Platform::WindowsX64, start);
        CHECK_FALSE(files.Here(f).here);
        CHECK_FALSE(files.Run(f));
        REQUIRE(files.Fetch(f));
        files.Wait();
        CHECK(files.Snapshot().phase == AppFilesSnapshot::Phase::Ready);
        CHECK((hub.asked[0].expected_sha256.empty() && !hub.asked[0].expected_size)); // nothing is checked
        CHECK((files.Run(f) && started.size() == 1 && Read(started[0]) == "one"));
        std::ofstream(started[0]) << "updated by itself";
        std::ofstream(files.Here(f).folder / "settings.ini") << "mine";
    }
    AppFiles files(hub, hub.Releases(), root, Platform::WindowsX64, start); // the next start
    hub.repos["a/b"] = {"v2", {{"Edit-2.exe", "two"}}};
    CHECK((files.Run(f) && Read(started.back()) == "updated by itself")); // a newer release does not come by itself
    REQUIRE(files.Fetch(f));                                              // only asked for
    files.Wait();
    CHECK(Read(files.Here(f).program) == "two");
    CHECK(Read(files.Here(f).folder / "settings.ini") == "mine");
    CHECK_FALSE(fs::exists(files.Here(f).folder / "Edit-1.exe"));
    CHECK_FALSE(files.Here({"kartmp", "tool-edit", "a/b", "Other", true}).here); // another is listed since

    hub.repos["a/b"].files = {{"notes.txt", "x"}}; // gone from the release: said, and what is there stays
    REQUIRE(files.Fetch(f));
    files.Wait();
    CHECK((files.Snapshot().phase == AppFilesSnapshot::Phase::Failed && files.Snapshot().About(f) && !files.Snapshot().error.empty()));
    hub.repos.clear();
    REQUIRE(files.Fetch(f));
    files.Wait();
    CHECK(files.Snapshot().phase == AppFilesSnapshot::Phase::Failed);
    CHECK(files.Here(f).here);

    fs::remove(files.Here(f).program); // deleted by hand: it can be had again
    CHECK_FALSE(files.Run(f));
    CHECK_FALSE(files.Here(f).here);
    fs::remove_all(root);
}
TEST_CASE("app files: the latest release has another file, or the very same one again") {
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "app-files-update";
    fs::remove_all(root);
    const std::string one(64, 'a'), two(64, 'b');
    Hub hub;
    hub.sha256 = one;
    hub.repos["a/b"] = {"v1.2", {{"PS5-Setup.exe", "one"}}};
    const AppFile f{"kartmp", "ps5", "a/b", "PS5-Setup", true};
    const auto release = [](const std::string &version, const std::string &name, const std::string &sha256) {
        update::Release r;
        r.tag = "v" + version, r.version = version;
        r.assets.push_back({name, "", 3, sha256});
        return r;
    };
    {
        AppFiles files(hub, hub.Releases(), root, Platform::WindowsX64, [](const fs::path &) { return true; });
        CHECK_FALSE(CompareWith(release("1.3", "PS5-Setup.exe", two), f, files.Here(f), Platform::WindowsX64).other); // not here at all
        REQUIRE(files.Fetch(f));
        files.Wait();
    }
    AppFiles files(hub, hub.Releases(), root, Platform::WindowsX64, [](const fs::path &) { return true; }); // the next start
    AppFileHere here = files.Here(f);
    REQUIRE((here.here && here.tag == "v1.2" && here.sha256 == one));
    const auto compare = [&](const update::Release &r) { return CompareWith(r, f, here, Platform::WindowsX64); };
    CHECK((!compare(release("1.3", "PS5-Setup.exe", one)).other && compare(release("1.3", "PS5-Setup.exe", one)).version == "1.3")); // attached again
    CHECK_FALSE(compare(release("1.3", "PS5-Setup-1.3.exe", one)).other); // under another name too
    CHECK((compare(release("1.3", "PS5-Setup.exe", two)).other && compare(release("1.3", "PS5-Setup.exe", two)).version == "1.2"));
    CHECK(compare(release("1.2", "PS5-Setup.exe", two)).other);        // replaced in its release
    CHECK_FALSE(compare(release("1.1", "PS5-Setup.exe", two)).other);  // an answer from before it came
    CHECK_FALSE(compare(release("1.3", "notes.txt", two)).other);      // a release without it
    CHECK_FALSE(compare(release("1.3", "PS5-Setup.AppImage", two)).other);
    CHECK((compare(release("1.3", "PS5-Setup.exe", "")).other && !compare(release("1.2", "PS5-Setup.exe", "")).other)); // no digest: by the version
    here.sha256.clear(); // came with launcher 0.4.0, which did not note it
    CHECK((compare(release("1.3", "PS5-Setup.exe", one)).other && !compare(release("1.2", "PS5-Setup.exe", one)).other));
    fs::remove_all(root);
}
