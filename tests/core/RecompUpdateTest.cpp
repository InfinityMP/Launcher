#include <doctest/doctest.h>

#include <atomic>

#include "OurGames.h"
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

TEST_CASE("recomp support: another author's pinned build by its hash when the launcher installed it, else by its version") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mkw = *catalog.Find("mkw");
    LibraryEntry entry;
    CHECK(SupportOf(Installed(mkw, "0.1.26"), entry) == RecompSupport::Supported);
    CHECK(SupportOf(Installed(mkw, "0.1.27"), entry) == RecompSupport::Unknown);
    CHECK(SupportOf(Installed(mkw, ""), entry) == RecompSupport::Untold);

    entry.package = mkw.infinity.packages.front().assets.front().name;
    entry.package_sha256 = mkw.infinity.packages.front().assets.front().sha256;
    CHECK(SupportOf(Installed(mkw, "0.1.26"), entry) == RecompSupport::Supported);
    entry.package_sha256 = "0123"; // another file under the same version: not the one Infinity knows
    CHECK(SupportOf(Installed(mkw, "0.1.26"), entry) == RecompSupport::Unknown);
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

TEST_CASE("recomp update: a chosen release is the plan's package; the setup runs again, to be sure where the app says it need not") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    ReleaseAsset chosen;
    chosen.name = "x.zip", chosen.sha256 = "cc";

    const SetupPlan mkw = PlanSetup(Installed(*catalog.Find("mkw"), "0.1.26"), HostFacts{}, false, &chosen);
    CHECK(mkw.package == &chosen);
    CHECK(mkw.update);
    CHECK((mkw.build && mkw.check && !mkw.needs_copy)); // an update may need its files built again, whatever its app says

    const SetupPlan mtf = PlanSetup(Installed(*catalog.Find("mtf"), "1.1.0"), HostFacts{}, false, &chosen);
    CHECK(mtf.package == &chosen);
    CHECK((mtf.build && !mtf.check)); // its game's code is built from the copy
    CHECK_FALSE(PlanSetup(Installed(*catalog.Find("mtf"), "1.1.0"), HostFacts{}, false).update);
}

TEST_CASE("recomp version: recorded with the package the launcher installed, else the pin's for a pinned package") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const InfinityProfile &mkw = catalog.Find("mkw")->infinity;
    LibraryEntry entry;
    CHECK(RecordedVersion(entry, mkw).empty()); // not installed by the launcher: not known
    entry.package = mkw.packages.front().assets.front().name;
    entry.package_sha256 = mkw.packages.front().assets.front().sha256;
    CHECK(RecordedVersion(entry, mkw) == mkw.version); // installed before the version was kept: the pinned one's
    entry.package_sha256 = "0123";
    CHECK(RecordedVersion(entry, mkw).empty());
    entry.package_version = "0.1.27";
    CHECK(RecordedVersion(entry, mkw) == "0.1.27");

    entry.game_id = "mkw", entry.install = "games/mkw";
    const std::vector<LibraryEntry> back = ReadLibraryJson(WriteLibraryJson({entry}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].package_version == "0.1.27");
}

TEST_CASE("recomp policy: Infinity's own recomp is always supported and updates itself; another author's is offered") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    CHECK(OwnRepo("InfinityMP/mtf-recompiled"));
    CHECK(OwnRepo("infinitymp/x"));
    CHECK_FALSE(OwnRepo("adriadam10/mkw-recomp"));
    CHECK_FALSE(OwnRepo("Vnnc1/MK8-online"));
    CHECK_FALSE(OwnRepo("InfinityMPx/y"));
    CHECK(SameOwner("Ann/kart", "ann/kartmp"));
    for (const char *other : {"annx/kart", "x/ann", "ann", "ann/", "/kart", ""}) {
        CAPTURE(other);
        CHECK_FALSE(SameOwner(other, "ann/kartmp"));
        CHECK_FALSE(SameOwner("ann/kartmp", other));
        CHECK_FALSE(SameOwner(other, other) != (std::string_view(other) == "annx/kart" || std::string_view(other) == "x/ann"));
    }

    // Infinity's builds wherever their repository is, and only those
    CHECK(OwnRecomp(Installed(*catalog.Find("dread"), "1")));
    CHECK_FALSE(OwnRecomp(Installed(*catalog.Find("mkw"), "1")));
    CHECK_FALSE(OwnRecomp(Installed(*catalog.Find("mk8"), "1")));

    const GameDescriptor &mtf = *catalog.Find("mtf");
    LibraryEntry entry;
    CHECK(SupportOf(Installed(mtf, "9.9.9"), entry) == RecompSupport::Supported); // any release of our own
    const ReleaseAsset &pinned = mtf.infinity.packages.front().assets.front();
    std::string newer_name = pinned.name;
    newer_name.replace(newer_name.find(mtf.infinity.version), mtf.infinity.version.size(), "9.0.0");
    const update::Release latest = ReleaseOf("9.0.0", {{newer_name, "u", 1, "ab"}});
    const auto asset = AutoUpdate(Installed(mtf, mtf.infinity.version), entry, HostFacts{}, latest);
    REQUIRE(asset);
    CHECK(asset->name == newer_name);
    CHECK_FALSE(AutoUpdate(Installed(mtf, "9.0.0"), entry, HostFacts{}, latest)); // up to date
    entry.held = true; // the player chose an older one: kept
    CHECK_FALSE(AutoUpdate(Installed(mtf, mtf.infinity.version), entry, HostFacts{}, latest));
    entry.held = false;
    update::Release pre = latest;
    pre.prerelease = true;
    CHECK_FALSE(AutoUpdate(Installed(mtf, mtf.infinity.version), entry, HostFacts{}, pre));

    const GameDescriptor &mkw = *catalog.Find("mkw"); // adriadam10's: offered, never taken by itself
    const update::Release mkw_latest = ReleaseOf("0.1.27", {{"mkw-recomp-0.1.27-windows-x64.zip", "u", 1, "aa"}});
    CHECK_FALSE(AutoUpdate(Installed(mkw, "0.1.26"), entry, HostFacts{}, mkw_latest));
    CHECK(SupportOf(Installed(mkw, "0.1.27"), entry) == RecompSupport::Unknown);
    CHECK(SupportOf(Installed(mkw, "0.1.26"), entry) == RecompSupport::Supported);
}

TEST_CASE("mod policy: every newer release of the online mod is taken, before and after it is installed") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mkw = *catalog.Find("mkw");
    const std::string &pinned = mkw.infinity.mod->version;
    const update::Release latest = ReleaseOf("9.0.1", {{"mkwmp-mod-9.0.1.zip", "u", 12, "dd"}});
    InstallFacts facts = Installed(mkw, "0.1.26");
    REQUIRE(AutoModUpdate(facts, latest)); // not installed yet: newer than the pin
    facts.mod_installed = true, facts.mod_version = pinned;
    REQUIRE(AutoModUpdate(facts, latest));
    CHECK(AutoModUpdate(facts, latest)->name == "mkwmp-mod-9.0.1.zip");
    facts.mod_version = "9.0.1";
    CHECK_FALSE(AutoModUpdate(facts, latest));
    CHECK_FALSE(AutoModUpdate(Installed(*catalog.Find("mk8"), "0.8.0"), latest)); // no online mod

    update::Release pre = ReleaseOf("9.1.0-rc1", {{"mkwmp-mod-9.1.0-rc1.zip", "u", 12, "dd"}});
    pre.prerelease = true;
    CHECK_FALSE(AutoModUpdate(facts, pre)); // only the player's choice
    REQUIRE(ModUpdateAsset(*mkw.infinity.mod, pre));
    facts.mod_version = "9.1.0-rc1"; // a pre-release installed goes on to the finished version
    CHECK(AutoModUpdate(facts, ReleaseOf("9.1.0", {{"mkwmp-mod-9.1.0.zip", "u", 12, "dd"}})));
}

TEST_CASE("mod policy: nothing of another author's mod is taken from its repository, nor the pinned one from the library") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    GameDescriptor game = *catalog.Find("mkw");
    ModSpec &mod = *game.infinity.mod;
    mod.asset.repo = "somebody/theirmod";
    InstallFacts facts = Installed(game, "0.1.26");
    facts.mod_installed = true, facts.mod_version = "1.0.0";
    const update::Release newer = ReleaseOf("9.0.1", {{"mkwmp-mod-9.0.1.zip", "u", 12, "dd"}});
    CHECK_FALSE(ModUpdateAsset(mod, newer));
    CHECK_FALSE(AutoModUpdate(facts, newer));
    CHECK_FALSE(ModNeedsInstall(facts));
    CHECK_FALSE(PlanSetup(facts, HostFacts{}, false).install_mod);
    CHECK_FALSE(PlanSetup(facts, HostFacts{}, true).install_mod);
    CHECK(PlanSetup(facts, HostFacts{}, true, nullptr, &mod.asset).install_mod); // the approved file, given to it
    update::Release same = ReleaseOf(mod.version, {{mod.asset.name, "u", 12, "dd"}});
    same.tag = mod.asset.tag;
    CHECK_FALSE(AutoModUpdate(facts, same));

    for (const char *near : {"infinitympx/mod", "x/infinitymp/mod", "infinitymp/", ""}) {
        mod.asset.repo = near;
        CHECK_FALSE(ModUpdateAsset(mod, newer));
    }
    mod.asset.repo = "InfinityMP/theirmod";
    CHECK(ModUpdateAsset(mod, newer));
}

TEST_CASE("mod policy: an older version the player chose stays, under the pin too") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mkw = *catalog.Find("mkw");
    const update::Release latest = ReleaseOf("9.0.1", {{"mkwmp-mod-9.0.1.zip", "u", 12, "dd"}});
    InstallFacts facts = Installed(mkw, "0.1.26");
    facts.mod_installed = true, facts.mod_version = "1.0.0";
    CHECK(ModNeedsInstall(facts));
    facts.mod_held = true;
    CHECK_FALSE(ModNeedsInstall(facts));
    CHECK_FALSE(AutoModUpdate(facts, latest));
    CHECK_FALSE(PlanSetup(facts, HostFacts{}, false).install_mod);
    facts.mod_installed = false; // gone: it is needed again
    CHECK(ModNeedsInstall(facts));

    CHECK(Holds("9.0.0", latest));
    CHECK_FALSE(Holds("9.0.1", latest));
    CHECK_FALSE(Holds("9.1.0-rc1", latest)); // newer than the latest: goes on to 9.1.0
    CHECK(Holds("9.0.1", std::nullopt));
}

TEST_CASE("offered release: a newer pre-release only to the player who wants them") {
    update::LatestSnapshot latest;
    update::ReleaseListSnapshot list;
    update::Release rc = ReleaseOf("2.1.0-rc2", {}), rc10 = ReleaseOf("2.1.0-rc10", {}), old = ReleaseOf("1.9.0-rc1", {});
    rc.prerelease = rc10.prerelease = old.prerelease = true;
    list.releases = {rc10, rc, ReleaseOf("2.0.0", {}), old};
    CHECK_FALSE(update::OfferedRelease(latest, list, true)); // the latest is not known
    latest.release = ReleaseOf("2.0.0", {});
    CHECK(update::OfferedRelease(latest, list, false)->version == "2.0.0");
    CHECK(update::OfferedRelease(latest, list, true)->version == "2.1.0-rc10");
    latest.release = ReleaseOf("2.1.0", {}); // it came out
    CHECK(update::OfferedRelease(latest, list, true)->version == "2.1.0");
}

TEST_CASE("mod update: the release's file is the pinned one's name with its version, checked by GitHub's SHA-256") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const ModSpec &mod = *catalog.Find("mkw")->infinity.mod;
    const std::string name = "mkwmp-mod-" + mod.version + ".zip";
    REQUIRE(mod.asset.name == name);
    const update::Release release = ReleaseOf("9.0.1", {{"mkwmp-mod-9.0.1.zip", "u", 12, "dd"}, {"mkwmp-server-9.0.1.zip", "s", 20, "ee"}});
    const auto asset = ModUpdateAsset(mod, release);
    REQUIRE(asset);
    CHECK(asset->name == "mkwmp-mod-9.0.1.zip");
    CHECK(asset->tag == "v9.0.1");
    CHECK(asset->sha256 == "dd");
    CHECK(asset->repo == mod.asset.repo);
    CHECK_FALSE(ModUpdateAsset(mod, ReleaseOf("9.0.1", {{"mkwmp-mod-9.0.1.zip", "u", 12, ""}}))); // never unchecked

    // chosen: the plan installs that release of the mod alone, and the recomp's setup makes sure of what it built
    InstallFacts facts = Installed(*catalog.Find("mkw"), "0.1.26");
    facts.mod_installed = true, facts.mod_version = mod.version;
    CHECK_FALSE(PlanSetup(facts, HostFacts{}, false).install_mod);
    const SetupPlan plan = PlanSetup(facts, HostFacts{}, false, nullptr, &*asset);
    CHECK(plan.install_mod);
    REQUIRE(plan.mod);
    CHECK(plan.mod->sha256 == asset->sha256);
    CHECK_FALSE(plan.package);
    CHECK((plan.build && plan.check));
    CHECK_FALSE(plan.needs_copy);
    facts.mod_version = "9.0.1"; // newer than the pin: kept, never put back to the pinned one
    CHECK_FALSE(PlanSetup(facts, HostFacts{}, false).install_mod);
}

TEST_CASE("recomp update: a setup that never finished, with an older recomp than Infinity's, gets the supported release first") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &goldeneye = *catalog.Find("goldeneye");
    InstallFacts unfinished = Installed(goldeneye, "1.0.0");
    unfinished.set_up = false;
    const SetupPlan plan = PlanSetup(unfinished, HostFacts{}, false);
    REQUIRE(plan.package);
    CHECK(plan.package->name == goldeneye.infinity.packages.front().assets.front().name);
    CHECK(plan.update);
    CHECK(plan.build);

    unfinished.version = goldeneye.infinity.version; // the supported one already: its own setup runs again
    CHECK_FALSE(PlanSetup(unfinished, HostFacts{}, false).package);
    CHECK_FALSE(PlanSetup(Installed(goldeneye, "1.0.0"), HostFacts{}, false).package); // set up: an update is the player's choice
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
    std::optional<std::vector<update::Release>> All() override {
        ++asked_;
        if (!answer_) return std::nullopt;
        update::Release pre = ReleaseOf("2.1.0-rc1", {});
        pre.prerelease = true;
        return std::vector<update::Release>{pre, ReleaseOf("2.0.0", {}), ReleaseOf("1.0.0", {})};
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

TEST_CASE("latest releases: a kept answer older than the version the game library names is asked again") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "infinity-tests" / "releases-at-least";
    std::filesystem::remove_all(dir);
    std::atomic<int> asked{0};
    {
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game"); // 2.0.0, kept on disk
        releases.Wait();
    }
    CHECK(asked == 1);
    { // a new start, the library naming 2.0.0: the kept answer is good enough
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game", false, "2.0.0");
        releases.Wait();
        CHECK(releases.Snapshot("a/game").kept);
    }
    CHECK(asked == 1);
    { // the library names 2.0.1: the kept 2.0.0 is out of date, GitHub is asked at once
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game", false, "2.0.1");
        releases.Wait();
        CHECK(asked == 2);
        CHECK_FALSE(releases.Snapshot("a/game").kept);
    }
    { // already shown from the disk when the library learns a newer one: asked again then
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.Ask("a/game");
        releases.Wait();
        CHECK(asked == 2);
        REQUIRE(releases.Snapshot("a/game").kept);
        releases.Ask("a/game", false, "2.0.1");
        releases.Wait();
        CHECK(asked == 3);
        releases.Ask("a/game", false, "2.0.1"); // answered by GitHub now: not again
        releases.Wait();
        CHECK(asked == 3);
    }
    std::filesystem::remove_all(dir);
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

TEST_CASE("releases: GitHub's list keeps pre-releases, marked, and leaves drafts out") {
    const char *json = R"([
      {"tag_name": "v1.2.0-rc1", "prerelease": true, "draft": false, "assets": []},
      {"tag_name": "v1.1.0", "prerelease": false, "draft": false,
       "assets": [{"name": "a.zip", "browser_download_url": "https://x/a.zip", "size": 3,
                   "digest": "sha256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"}]},
      {"tag_name": "v1.3.0", "draft": true, "assets": []}
    ])";
    const auto all = update::ParseGitHubReleases(json);
    REQUIRE(all);
    REQUIRE(all->size() == 2);
    CHECK((*all)[0].prerelease);
    CHECK((*all)[0].version == "1.2.0-rc1");
    CHECK((*all)[1].assets[0].sha256 == std::string(64, 'a'));
    const auto back = update::ParseGitHubReleases(update::GitHubReleasesJson(*all)); // a kept list reads back
    REQUIRE(back);
    REQUIRE(back->size() == 2);
    CHECK((*back)[0].prerelease);
    CHECK(update::ParseGitHubRelease(update::GitHubReleaseJson((*all)[0]))->prerelease);
    CHECK_FALSE(update::ParseGitHubReleases("{}"));
}

TEST_CASE("latest releases: a repository's list is asked once, kept, and stands in when GitHub refuses") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "infinity-tests" / "releases-list";
    std::filesystem::remove_all(dir);
    std::atomic<int> asked{0};
    {
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, true); }, dir);
        releases.AskList("a/game");
        releases.AskList("a/game"); // once
        releases.Wait();
        const update::ReleaseListSnapshot s = releases.ListSnapshot("a/game");
        CHECK(s.phase == update::AskPhase::Known);
        REQUIRE(s.releases.size() == 3);
        CHECK(s.releases[0].prerelease);
        CHECK(releases.Snapshot("a/game").phase == update::AskPhase::Idle); // the latest is asked on its own
    }
    CHECK(asked == 1);
    {
        update::LatestReleases releases([&](const std::string &) { return std::make_unique<CountingSource>(asked, false); }, dir);
        releases.AskList("a/game", true);
        releases.Wait();
        CHECK(releases.ListSnapshot("a/game").phase == update::AskPhase::Known);
        CHECK(releases.ListSnapshot("a/game").kept);
        CHECK(releases.ListSnapshot("a/game").releases.size() == 3);
    }
    CHECK(asked == 2);
}
