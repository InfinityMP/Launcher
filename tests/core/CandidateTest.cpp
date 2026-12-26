// A release candidate beside the finished launcher (core/platform/Candidate.h): what each of them uses, and that neither reaches
// the other's.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/config/DataLocation.h"
#include "core/games/ApprovedMods.h"
#include "core/games/GameLibrary.h"
#include "core/online/Endpoints.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"
#include "core/update/SelfUpdate.h"

using namespace infinity::core;
namespace fs = std::filesystem;

namespace {

struct AsCandidate {
    AsCandidate() { platform::UseCandidate(true); }
    ~AsCandidate() { platform::UseCandidate(false); }
};

// A variable out of the way, or at a value, while a test runs.
class Env {
  public:
    explicit Env(const char *name, const std::string &value = "") : name_(name) {
        if (const char *v = std::getenv(name)) was_ = v;
        Set(value);
    }
    ~Env() { Set(was_); }

  private:
    void Set(const std::string &value) const {
#ifdef _WIN32
        _putenv_s(name_, value.c_str());
#else
        value.empty() ? unsetenv(name_) : setenv(name_, value.c_str(), 1);
#endif
    }
    const char *name_;
    std::string was_;
};

class Kept final : public settings::ISettings {
  public:
    std::string Get(std::string_view key) const override {
        const auto it = values.find(std::string(key));
        return it == values.end() ? "" : it->second;
    }
    void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
    std::map<std::string, std::string> values;
};

} // namespace

TEST_CASE("candidate: its network is its own, and its games are told of it") {
    const Env identity("INFINITY_IDENTITY"), beholder("INFINITY_BEHOLDER"), accounts("INFINITY_ACCOUNTS_DIR");
    Kept settings;
    {
        const online::SettingsEndpoints finished(settings);
        CHECK(online::SdkEnvironment(finished).empty()); // the games know the live network, and find the player's own sign-in
        CHECK(games::ApproverIdentity() == "https://id.infinitymp.dev");
        CHECK(platform::AccountsDir().empty());
        CHECK_FALSE(online::IsOfficialIdentity("https://id-v2.infinitymp.dev"));
    }
    const AsCandidate candidate;
    online::SettingsEndpoints endpoints(settings);
    CHECK(endpoints.Identity() == "https://id-v2.infinitymp.dev");
    CHECK(endpoints.Beholder() == "https://beholder-v2.infinitymp.dev");
    CHECK(games::ApproverIdentity() == "https://id-v2.infinitymp.dev");
    CHECK(online::IsOfficialIdentity(endpoints.Identity())); // no warning of a community service
    CHECK(online::IsOfficialBeholder(endpoints.Beholder()));
    CHECK_FALSE(online::GamesKnowIdentity(endpoints.Identity()));
    CHECK_FALSE(online::GamesKnowBeholder(endpoints.Beholder()));
    const auto told = online::SdkEnvironment(endpoints);
    CHECK(told.at("INFINITY_IDENTITY") == "https://id-v2.infinitymp.dev");
    CHECK(told.at("INFINITY_BEHOLDER") == "https://beholder-v2.infinitymp.dev");
    CHECK(told.at("INFINITY_ACCOUNTS_DIR") == platform::ToUtf8(platform::LauncherDataDir() / "accounts"));
    CHECK(endpoints.SetIdentity("https://id-v2.infinitymp.dev")); // its own: no address kept
    CHECK(settings.values["identity_url"].empty());
    const Env elsewhere("INFINITY_ACCOUNTS_DIR", "somewhere");
    CHECK(platform::AccountsDir() == "somewhere");
}

TEST_CASE("candidate: its data, its portable folder and its games are beside the finished launcher's, never in them") {
    const Env data_dir("INFINITY_DATA_DIR");
    const fs::path app = fs::temp_directory_path() / "infinity-tests" / "candidate";
    fs::remove_all(app);
    fs::create_directories(app / "data");
    std::ofstream(app / "data" / "settings.json") << "{}";
    REQUIRE(config::EnsureDataIni(app)); // the finished one, made portable
    const auto finished = config::ResolveDataFolder({}, app);
    CHECK(finished.folder.filename() == "data");
    const fs::path user = platform::UserLauncherDataDir(), games = games::GameLibrary::DefaultLibraryRoot();
    {
        const AsCandidate candidate; // unpacked over it
        REQUIRE(config::EnsureDataIni(app));
        CHECK(fs::exists(app / "infinity-preview.ini"));
        const auto own = config::ResolveDataFolder({}, app);
        CHECK(own.folder == platform::UserLauncherDataDir());
        CHECK(own.folder != user);
        CHECK(own.folder.parent_path() == user.parent_path());
        CHECK(config::PortableDataFolder(app) == app / "data-preview");
        CHECK(games::GameLibrary::DefaultLibraryRoot() != games);
        CHECK(games::GameLibrary::DefaultLibraryRoot().parent_path() == games.parent_path());
        std::ifstream in(app / "infinity-preview.ini");
        const std::string said{std::istreambuf_iterator<char>(in), {}};
        CHECK(said.find("Launcher Preview") != std::string::npos);
        CHECK(said.find("infinity-launcher-preview") != std::string::npos);
        CHECK(said.find("\"data-preview\"") != std::string::npos);
    }
    CHECK(config::ResolveDataFolder({}, app).folder == finished.folder); // back: as it was
    fs::remove_all(app);
}

namespace {

// Finished 0.1.17, and candidates of 0.2.0; with `done`, 0.2.0 too.
class Published final : public update::IReleaseSource {
  public:
    explicit Published(bool done) : done_(done) {}
    std::optional<update::Release> Latest() override { return Named(done_ ? "v0.2.0" : "v0.1.17"); }
    std::optional<std::vector<update::Release>> All() override {
        std::vector<update::Release> all{Named("v0.1.17"), Named("v0.2.0-rc.10"), Named("v0.2.0-rc.9")};
        if (done_) all.push_back(Named("v0.2.0"));
        return all;
    }

  private:
    static update::Release Named(const std::string &tag) {
        update::Release r;
        r.tag = tag, r.version = update::TagVersion(tag), r.prerelease = update::StageOf(tag) != update::Stage::Final;
        for (const char *name : {"infinity-launcher-windows-x64.zip", "infinity-updater-windows-x64.exe", "infinity-launcher-linux-x86_64.zip",
                                 "infinity-updater-linux-x86_64"})
            r.assets.push_back({name, std::string("https://github.com/x/") + name, 4, std::string(64, 'a')});
        return r;
    }
    bool done_;
};

class Nothing final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};

std::string Offered(const std::string &current, bool done) {
    Published source(done);
    Nothing downloads;
    update::SelfLocation self;
    self.windows = true;
    self.file = fs::temp_directory_path() / "infinity-tests" / "candidate-update" / "infinity-launcher.exe";
    update::SelfUpdater updater(source, downloads, current, self.file.parent_path() / "data", self);
    for (int i = 0; i < 300 && updater.Snapshot().phase == update::UpdateSnapshot::Phase::Idle; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto now = updater.Snapshot();
    return now.phase == update::UpdateSnapshot::Phase::Available ? now.version : "";
}

} // namespace

TEST_CASE("candidate: goes on to the next candidate and to the finished version; a finished launcher is never offered one") {
    CHECK(Offered("0.1.16", false) == "0.1.17");
    CHECK(Offered("0.1.17", false).empty());
    CHECK(Offered("0.2.0-rc.1", false) == "0.2.0-rc.10");
    CHECK(Offered("0.2.0-rc.10", false).empty());
    CHECK(Offered("0.2.0-rc.10", true) == "0.2.0");
    CHECK(Offered("0.1.17", true) == "0.2.0");
    CHECK(Offered("0.2.0", true).empty());
}
