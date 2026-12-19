#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace infinity::core::update {

// A file of a release, as GitHub lists it: its SHA-256 from GitHub's own digest ("sha256:<hex>"), never guessed.
struct ReleaseAsset {
    std::string name, url;
    uint64_t size = 0;
    std::string sha256; // lower-case hex; "" when GitHub gave none (such an asset is never installed)
};

struct Release {
    std::string tag, version; // "v0.2.0", "0.2.0"
    std::string notes;        // its body (Markdown)
    bool prerelease = false;  // not a finished version: GitHub's "pre-release", or its tag says so (StageOf)
    std::vector<ReleaseAsset> assets;
};

// How finished a tag says its version is: "v2.0.19" Final, "alpha-v2.0.19-rc.1" Alpha, "v1.0-beta2" Beta, "v1.0-rc1"
// Candidate (a "pre" or "preview" too). Another suffix ("v0.12.0-infinity.1") says nothing: Final.
enum class Stage { Final, Alpha, Beta, Candidate };
Stage StageOf(std::string_view tag);
// A tag's version: "v0.1.26" -> "0.1.26", "alpha-v2.0.19-rc.1" -> "2.0.19-rc.1".
std::string TagVersion(std::string_view tag);

// Where releases come from (GitHub's latest release of a repository, or a fake one).
class IReleaseSource {
  public:
    virtual ~IReleaseSource() = default;
    // The latest finished release; a pre-release (marked) only when the repository has nothing else. Nothing when it
    // cannot be asked (offline, rate-limited) or there is none.
    virtual std::optional<Release> Latest() = 0;
    // Every published release, newest first (pre-releases too, marked); nothing when it cannot be asked.
    virtual std::optional<std::vector<Release>> All() { return std::nullopt; }
};

// GET https://api.github.com/repos/<repo>/releases/latest, which leaves out drafts and what is marked a pre-release. One
// whose tag alone says it is a pre-release, or none, and the list is asked for the newest finished one.
class GitHubReleases final : public IReleaseSource {
  public:
    explicit GitHubReleases(std::string repo) : repo_(std::move(repo)) {}
    std::optional<Release> Latest() override;
    // GET .../releases?per_page=30: the newest 30, drafts left out
    std::optional<std::vector<Release>> All() override;

  private:
    std::optional<std::string> Get(const std::string &url, int *status = nullptr) const; // status: what GitHub answered
    std::string repo_;
};

// The newest finished release of a list by its version, else the newest pre-release; null for an empty one.
const Release *NewestRelease(const std::vector<Release> &releases);
// GitHub's release JSON (a pre-release marked); nothing when it is not one, or is a draft.
std::optional<Release> ParseGitHubRelease(std::string_view json);
// GitHub's list of releases (drafts left out, pre-releases marked); nothing when it is not one.
std::optional<std::vector<Release>> ParseGitHubReleases(std::string_view json);
// A release (a list) written as GitHub's JSON, what ParseGitHubRelease (ParseGitHubReleases) reads back: a kept answer.
std::string GitHubReleaseJson(const Release &release);
std::string GitHubReleasesJson(const std::vector<Release> &releases);
// "1.2.10" against "v1.2.9": below 0, 0 or above 0 as a is older, the same or newer (numbers compared as numbers, in a
// "-suffix" too: "rc2" before "rc10"; one with a suffix is older than the same without).
int CompareVersions(std::string_view a, std::string_view b);
// The launcher's own file for this machine in a release: "infinity-launcher-windows-x64.exe" on Windows,
// "infinity-launcher-x86_64.AppImage" when this one runs as an AppImage, else "infinity-launcher-linux-x86_64".
// package: infinity-updater can install a ZIP (the files and the release's update.json): one is taken first.
const ReleaseAsset *LauncherAsset(const Release &release, bool windows, bool appimage, bool package = false);
// infinity-updater alone (infinity-updater-windows-x64.exe, infinity-updater-linux-x86_64): what a launcher without one
// beside it fetches to install the release's package.
const ReleaseAsset *UpdaterAsset(const Release &release, bool windows);

} // namespace infinity::core::update
