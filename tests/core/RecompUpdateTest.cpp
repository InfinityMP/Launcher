#include <doctest/doctest.h>

#include <atomic>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/RecompSupport.h"
#include "core/update/LatestReleases.h"

using namespace infinity::core::games;
namespace update = infinity::core::update;

namespace {

update::Release ReleaseOf(const std::string &version, std::vector<update::ReleaseAsset> assets) {
    update::Release r;
    r.version = version, r.tag = "v" + version;
    r.assets = std::move(assets);
    return r;
}

InstallFacts Installed(const GameDescriptor &game, const std::string &version) {
    InstallFacts f;
    f.game = &game;
    f.installed = true, f.set_up = true;
    f.version = version;
    return f;
}

} // namespace

TEST_CASE("recomp update: the release's file is the pinned one's name with its version, checked by GitHub's SHA-256") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const InfinityProfile &mkw = catalog.Find("mkw")->infinity;
    const update::Release release =
        ReleaseOf("0.1.27", {{"mkw-recomp-0.1.27-windows-x64.zip", "u1", 100, "aa"}, {"mkw-recomp-0.1.27-windows-x64-noavx2.zip", "u2", 90, "bb"},
                             {"mkw-recomp-0.1.27-x86_64.AppImage", "u3", 80, ""}});
    HostFacts host;
    const auto asset = UpdateAsset(mkw, host, release);
    REQUIRE(asset);
    CHECK(asset->name == "mkw-recomp-0.1.27-windows-x64.zip");
    CHECK(asset->tag == "v0.1.27");
    CHECK(asset->sha256 == "aa");
    CHECK(asset->size == 100);
    CHECK(asset->strip == "mkw-recomp/");
    CHECK(asset->repo == "adriadam10/mkw-recomp");

    host.avx2 = false;
    REQUIRE(UpdateAsset(mkw, host, release));
    CHECK(UpdateAsset(mkw, host, release)->name == "mkw-recomp-0.1.27-windows-x64-noavx2.zip");

    host = {};
    host.platform = Platform::LinuxX64;
    CHECK_FALSE(UpdateAsset(mkw, host, release)); // GitHub gave it no SHA-256: never installed unchecked
    CHECK_FALSE(UpdateAsset(mkw, HostFacts{}, ReleaseOf("0.1.27", {})));
    CHECK(RecompRepo(mkw) == "adriadam10/mkw-recomp");
}

TEST_CASE("recomp support: the pinned build by its hash when the launcher installed it, else by its version") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mtf = *catalog.Find("mtf");
    LibraryEntry entry;
    CHECK(SupportOf(Installed(mtf, "1.1.0"), entry) == RecompSupport::Supported);
    CHECK(SupportOf(Installed(mtf, "1.2.0"), entry) == RecompSupport::Unknown);
    CHECK(SupportOf(Installed(mtf, ""), entry) == RecompSupport::Untold);

    entry.package = mtf.infinity.packages.front().assets.front().name;
    entry.package_sha256 = mtf.infinity.packages.front().assets.front().sha256;
    CHECK(SupportOf(Installed(mtf, "1.1.0"), entry) == RecompSupport::Supported);
    entry.package_sha256 = "0123"; // another file under the same version: not the one Infinity knows
    CHECK(SupportOf(Installed(mtf, "1.1.0"), entry) == RecompSupport::Unknown);
}

TEST_CASE("recomp update: newer than the folder's version, or than the pin when the folder does not say") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mkw = *catalog.Find("mkw");
    CHECK(IsNewer(ReleaseOf("0.1.27", {}), Installed(mkw, "0.1.26")));
    CHECK_FALSE(IsNewer(ReleaseOf("0.1.26", {}), Installed(mkw, "0.1.26")));
    CHECK_FALSE(IsNewer(ReleaseOf("0.1.25", {}), Installed(mkw, "0.1.26")));
    CHECK(IsNewer(ReleaseOf("0.1.27", {}), Installed(mkw, "")));
    CHECK_FALSE(IsNewer(ReleaseOf("0.1.26", {}), Installed(mkw, "")));
}

TEST_CASE("recomp update: a chosen release is the plan's package; the setup runs again only for a recomp built from the copy") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    ReleaseAsset chosen;
    chosen.name = "x.zip", chosen.sha256 = "cc";

    const SetupPlan mkw = PlanSetup(Installed(*catalog.Find("mkw"), "0.1.26"), HostFacts{}, false, &chosen);
    CHECK(mkw.package == &chosen);
    CHECK(mkw.update);
    CHECK_FALSE(mkw.build); // its code ships in its program

    const SetupPlan mtf = PlanSetup(Installed(*catalog.Find("mtf"), "1.1.0"), HostFacts{}, false, &chosen);
    CHECK(mtf.package == &chosen);
    CHECK(mtf.build); // its game's code is built from the copy
    CHECK_FALSE(PlanSetup(Installed(*catalog.Find("mtf"), "1.1.0"), HostFacts{}, false).update);
}

namespace {

class CountingSource final : public update::IReleaseSource {
  public:
    CountingSource(std::atomic<int> &asked, bool answer) : asked_(asked), answer_(answer) {}
    std::optional<update::Release> Latest() override {
        ++asked_;
        if (!answer_) return std::nullopt;
        return ReleaseOf("2.0.0", {});
    }

  private:
    std::atomic<int> &asked_;
    bool answer_;
};

} // namespace

TEST_CASE("latest releases: asked once unless asked again; a refusal is kept as Failed") {
    std::atomic<int> asked{0};
    update::LatestReleases releases([&](const std::string &repo) { return std::make_unique<CountingSource>(asked, repo == "a/ok"); });
    CHECK(releases.Snapshot("a/ok").phase == update::LatestSnapshot::Phase::Idle);
    releases.Ask("a/ok");
    releases.Wait();
    const update::LatestSnapshot ok = releases.Snapshot("a/ok");
    CHECK(ok.phase == update::LatestSnapshot::Phase::Known);
    REQUIRE(ok.release);
    CHECK(ok.release->version == "2.0.0");
    releases.Ask("a/ok");
    releases.Wait();
    CHECK(asked == 1);
    releases.Ask("a/ok", true);
    releases.Wait();
    CHECK(asked == 2);

    releases.Ask("a/refused");
    releases.Wait();
    CHECK(releases.Snapshot("a/refused").phase == update::LatestSnapshot::Phase::Failed);
}

TEST_CASE("latest releases: an answer is kept on disk, used while fresh and when GitHub refuses") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "infinity-tests" / "releases-kept";
    std::filesystem::remove_all(dir);
    std::atomic<int> asked{0};
    {
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game");
        releases.Wait();
        CHECK_FALSE(releases.Snapshot("a/game").kept);
    }
    CHECK(asked == 1);
    { // a new start: the kept answer, GitHub not asked
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game");
        releases.Wait();
        const update::LatestSnapshot s = releases.Snapshot("a/game");
        CHECK(s.phase == update::LatestSnapshot::Phase::Known);
        CHECK(s.kept);
        REQUIRE(s.release);
        CHECK(s.release->version == "2.0.0");
    }
    CHECK(asked == 1);
    { // the player checks, GitHub refuses: the last answer still
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, false); }, dir);
        releases.Ask("a/game", true);
        releases.Wait();
        CHECK(releases.Snapshot("a/game").phase == update::LatestSnapshot::Phase::Known);
        CHECK(releases.Snapshot("a/game").kept);
    }
    CHECK(asked == 2);
}

TEST_CASE("releases: a kept release reads back as it was, its files' SHA-256 included") {
    update::Release r = ReleaseOf("1.2.0", {{"a.zip", "https://x/a.zip", 5, std::string(64, 'a')}});
    r.notes = "notes";
    const auto back = update::ParseGitHubRelease(update::GitHubReleaseJson(r));
    REQUIRE(back);
    CHECK(back->tag == "v1.2.0");
    CHECK(back->notes == "notes");
    REQUIRE(back->assets.size() == 1);
    CHECK(back->assets[0].sha256 == std::string(64, 'a'));
    CHECK(back->assets[0].size == 5);
}
