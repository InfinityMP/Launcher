#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/update/Releases.h"
#include "core/update/SelfUpdate.h"

using namespace infinity::core::update;
namespace fs = std::filesystem;

TEST_CASE("update: GitHub's release read, its SHA-256 from its digest; drafts and pre-releases ignored") {
    const auto r = ParseGitHubRelease(R"({"tag_name":"v0.2.0","draft":false,"prerelease":false,"body":"Notes",
        "assets":[{"name":"infinity-launcher-windows-x64.exe","size":10,"browser_download_url":"https://github.com/x/y.exe",
                   "digest":"sha256:ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789"},
                  {"name":"infinity-launcher-linux-x86_64","size":5,"browser_download_url":"https://github.com/x/y"},
                  {"name":"evil","size":1,"browser_download_url":"http://plain/evil"}]})");
    REQUIRE(r);
    CHECK(r->version == "0.2.0");
    CHECK(r->notes == "Notes");
    REQUIRE(r->assets.size() == 2);
    CHECK(r->assets[0].sha256 == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    CHECK(r->assets[1].sha256.empty());
    CHECK(LauncherAsset(*r, true, false) == &r->assets[0]);
    CHECK(LauncherAsset(*r, false, false) == &r->assets[1]);
    CHECK(LauncherAsset(*r, false, true) == nullptr);
    CHECK_FALSE(ParseGitHubRelease(R"({"tag_name":"v1","draft":true})"));
    const auto marked = ParseGitHubRelease(R"({"tag_name":"v1","prerelease":true})");
    REQUIRE(marked);
    CHECK(marked->prerelease);
    CHECK_FALSE(ParseGitHubRelease("not json"));
}

TEST_CASE("update: versions compared as numbers") {
    CHECK(CompareVersions("0.1.10", "v0.1.9") > 0);
    CHECK(CompareVersions("v1.0.0", "1.0") == 0);
    CHECK(CompareVersions("1.0.0-rc1", "1.0.0") < 0);
    CHECK(CompareVersions("1.0.0-rc2", "1.0.0-rc10") < 0); // numbers, not letters
    CHECK(CompareVersions("1.0.0-rc.1", "1.0.0-rc1") == 0);
    CHECK(CompareVersions("1.0.0-alpha2", "1.0.0-beta1") < 0);
    CHECK(CompareVersions("1.0.0-beta3", "1.0.0-rc1") < 0);
    CHECK(CompareVersions("1.0.0-rc.1", "1.0.0-rc.1.1") < 0);
    CHECK(CompareVersions("alpha-v2.0.19-rc.1", "2.0.18") > 0);
    CHECK(CompareVersions("alpha-v2.0.19-rc.1", "2.0.19") < 0);
    CHECK(CompareVersions("0.2.0", "0.10.0") < 0);
}

TEST_CASE("update: the new file put in the old one's place, the old one kept aside then taken away") {
    const fs::path dir = fs::temp_directory_path() / "infinity-update-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path app = dir / "app.exe", fresh = dir / "app.exe.new";
    std::ofstream(app) << "old";
    std::ofstream(fresh) << "new";
    std::string error;
    REQUIRE(SwapInPlace(app, fresh, error));
    std::ifstream in(app);
    std::string text;
    in >> text;
    in.close();
    CHECK(text == "new");
    CHECK(fs::exists(dir / "app.exe.old"));
    CHECK_FALSE(fs::exists(fresh));
    RemoveLeftover(app);
    CHECK_FALSE(fs::exists(dir / "app.exe.old"));
    CHECK_FALSE(SwapInPlace(app, dir / "missing", error)); // nothing to put in: the old one back
    CHECK(fs::exists(app));
    fs::remove_all(dir);
}
namespace {

class OneRelease final : public IReleaseSource {
  public:
    std::optional<Release> Latest() override {
        Release r;
        r.version = "99.0.0";
        auto asset = [](const char *name) {
            ReleaseAsset a;
            a.name = name, a.url = std::string("https://github.com/x/") + name, a.size = 4, a.sha256 = std::string(64, 'a');
            return a;
        };
        r.assets = {asset("infinity-launcher-windows-x64.exe"), asset("infinity-launcher-windows-x64.zip"),
                    asset("infinity-updater-windows-x64.exe"), asset("infinity-launcher-linux-x86_64"),
                    asset("infinity-launcher-linux-x86_64.zip"), asset("infinity-updater-linux-x86_64"),
                    asset("infinity-launcher-x86_64.AppImage"), asset("infinity-launcher-x86_64.AppImage.zip")};
        return r;
    }
};

class Fetched final : public infinity::core::system::IDownloader {
  public:
    std::mutex m;
    std::vector<std::string> urls;
    infinity::core::system::DownloadResult Download(const infinity::core::system::DownloadRequest &request, const ProgressHandler &,
                                                    const std::atomic<bool> &) override {
        {
            const std::lock_guard lock(m);
            urls.push_back(request.url);
        }
        std::filesystem::create_directories(request.destination.parent_path());
        std::ofstream(request.destination, std::ios::binary) << "data";
        infinity::core::system::DownloadResult r;
        r.status = infinity::core::system::DownloadResult::Status::Done;
        return r;
    }
};

} // namespace

TEST_CASE("update: every release file has its updater; a launcher without one beside it fetches the release's first") {
    OneRelease source;
    const Release r = *source.Latest();
    CHECK(LauncherAsset(r, true, false, true)->name == "infinity-launcher-windows-x64.zip");
    CHECK(LauncherAsset(r, false, true, true)->name == "infinity-launcher-x86_64.AppImage.zip");
    CHECK(LauncherAsset(r, false, false, true)->name == "infinity-launcher-linux-x86_64.zip");
    CHECK(LauncherAsset(r, true, false, false)->name == "infinity-launcher-windows-x64.exe");
    CHECK(UpdaterAsset(r, true)->name == "infinity-updater-windows-x64.exe");
    CHECK(UpdaterAsset(r, false)->name == "infinity-updater-linux-x86_64");

    // a launcher alone in its folder (no infinity-updater beside it): the release's is put back beside it at the first
    // check, before any update; the update then downloads only its package
    const std::filesystem::path data = std::filesystem::temp_directory_path() / "infinity-tests" / "self-update";
    std::filesystem::remove_all(data);
    SelfLocation self;
#if defined(_WIN32)
    self.windows = true;
    self.file = data / "app" / "infinity-launcher.exe";
    const std::filesystem::path beside = data / "app" / "infinity-updater.exe";
    const char *tool = "infinity-updater-windows-x64.exe", *package = "infinity-launcher-windows-x64.zip";
#else
    self.file = data / "app" / "infinity-launcher";
    const std::filesystem::path beside = data / "app" / "infinity-updater";
    const char *tool = "infinity-updater-linux-x86_64", *package = "infinity-launcher-linux-x86_64.zip";
#endif
    std::filesystem::create_directories(self.file.parent_path());
    std::ofstream(self.file) << "launcher";
    Fetched downloads;
    auto wait = [](auto done) {
        for (int i = 0; i < 300 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return done();
    };
    {
        SelfUpdater updater(source, downloads, "0.1.0", data, self);
        REQUIRE(wait([&] { return std::filesystem::exists(beside); }));
        REQUIRE(wait([&] { return updater.Snapshot().phase == UpdateSnapshot::Phase::Available; }));
        CHECK(updater.Current() == "0.1.0");
        CHECK_FALSE(updater.Snapshot().dismissed);
        updater.Dismiss(); // "Not now": not offered again in this run, still there to install
        CHECK(updater.Snapshot().dismissed);
        CHECK(updater.Snapshot().phase == UpdateSnapshot::Phase::Available);
        updater.Install();
        REQUIRE(wait([&] { return updater.Snapshot().phase == UpdateSnapshot::Phase::Ready; }));
    }
    {
        const std::lock_guard lock(downloads.m);
        REQUIRE(downloads.urls.size() == 2);
        CHECK(downloads.urls[0].ends_with(tool));
        CHECK(downloads.urls[1].ends_with(package));
        downloads.urls.clear();
    }

    // deleted while it runs, or before a start: back again (the one it found is gone)
    std::filesystem::remove(beside);
    {
        SelfUpdater again(source, downloads, "0.1.0", data, self);
        CHECK(wait([&] { return std::filesystem::exists(beside); }));
    }
}

TEST_CASE("releases: a tag says whether its version is finished, however GitHub marks it") {
    CHECK(StageOf("v2.0.19") == Stage::Final);
    CHECK(StageOf("v0.6.1.6") == Stage::Final);
    CHECK(StageOf("v0.12.0-infinity.1") == Stage::Final); // a suffix that says nothing of it
    CHECK(StageOf("v9.99.9-rc1") == Stage::Candidate);
    CHECK(StageOf("v0.2.0-rc.6") == Stage::Candidate);
    CHECK(StageOf("v1.0-PRE2") == Stage::Candidate);
    CHECK(StageOf("v1.0.0-beta") == Stage::Beta);
    CHECK(StageOf("alpha-v2.0.19-rc.1") == Stage::Alpha);
    CHECK(TagVersion("v0.1.27") == "0.1.27");
    CHECK(TagVersion("1.0") == "1.0");
    CHECK(TagVersion("alpha-v2.0.19-rc.1") == "2.0.19-rc.1");
    const auto unticked = ParseGitHubRelease(R"({"tag_name":"v9.99.9-rc1","draft":false,"prerelease":false})");
    REQUIRE(unticked);
    CHECK(unticked->prerelease);
}

TEST_CASE("releases: the newest is a finished one while there is any") {
    auto release = [](const char *tag) {
        Release r;
        r.tag = tag, r.version = TagVersion(tag), r.prerelease = StageOf(tag) != Stage::Final;
        return r;
    };
    CHECK(NewestRelease({}) == nullptr);
    const std::vector<Release> mixed{release("v2.0.0-rc1"), release("v1.9.0"), release("v1.10.0"), release("v1.8.0")};
    REQUIRE(NewestRelease(mixed));
    CHECK(NewestRelease(mixed)->version == "1.10.0");
    const std::vector<Release> early{release("v0.2.0-rc.2"), release("v0.2.0-rc.10"), release("v0.2.0-rc.9")}; // nothing finished yet
    REQUIRE(NewestRelease(early));
    CHECK(NewestRelease(early)->version == "0.2.0-rc.10");
}
