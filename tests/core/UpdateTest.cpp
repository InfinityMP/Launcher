#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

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
    CHECK_FALSE(ParseGitHubRelease(R"({"tag_name":"v1","prerelease":true})"));
    CHECK_FALSE(ParseGitHubRelease("not json"));
}

TEST_CASE("update: versions compared as numbers") {
    CHECK(CompareVersions("0.1.10", "v0.1.9") > 0);
    CHECK(CompareVersions("v1.0.0", "1.0") == 0);
    CHECK(CompareVersions("1.0.0-rc1", "1.0.0") < 0);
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