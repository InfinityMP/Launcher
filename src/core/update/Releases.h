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
    bool prerelease = false;  // GitHub's "pre-release": only in a list of every release
    std::vector<ReleaseAsset> assets;
};

// Where releases come from (GitHub's latest release of a repository, or a fake one).
class IReleaseSource {
  public:
    virtual ~IReleaseSource() = default;
    // The latest published release; nothing when it cannot be asked (offline, rate-limited) or there is none.
    virtual std::optional<Release> Latest() = 0;
    // Every published release, newest first (pre-releases too, marked); nothing when it cannot be asked.
    virtual std::optional<std::vector<Release>> All() { return std::nullopt; }
};

// GET https://api.github.com/repos/<repo>/releases/latest (published releases only, never a draft or a pre-release).
class GitHubReleases final : public IReleaseSource {
  public:
    explicit GitHubReleases(std::string repo) : repo_(std::move(repo)) {}
    std::optional<Release> Latest() override;
    // GET .../releases?per_page=30: the newest 30, drafts left out
    std::optional<std::vector<Release>> All() override;

  private:
    std::optional<std::string> Get(const std::string &url) const;
    std::string repo_;
};

// GitHub's release JSON; nothing when it is not one.
std::optional<Release> ParseGitHubRelease(std::string_view json);
// GitHub's list of releases (drafts left out, pre-releases marked); nothing when it is not one.
std::optional<std::vector<Release>> ParseGitHubReleases(std::string_view json);
// A release (a list) written as GitHub's JSON, what ParseGitHubRelease (ParseGitHubReleases) reads back: a kept answer.
std::string GitHubReleaseJson(const Release &release);
std::string GitHubReleasesJson(const std::vector<Release> &releases);
// "1.2.10" against "v1.2.9": below 0, 0 or above 0 as a is older, the same or newer (numbers compared as numbers; a
// "-suffix" is older than none).
int CompareVersions(std::string_view a, std::string_view b);
// The launcher's own file for this machine in a release: "infinity-launcher-windows-x64.exe" on Windows,
// "infinity-launcher-x86_64.AppImage" when this one runs as an AppImage, else "infinity-launcher-linux-x86_64".
// package: infinity-updater can install a ZIP (the files and the release's update.json): one is taken first.
const ReleaseAsset *LauncherAsset(const Release &release, bool windows, bool appimage, bool package = false);
// infinity-updater alone (infinity-updater-windows-x64.exe, infinity-updater-linux-x86_64): what a launcher without one
// beside it fetches to install the release's package.
const ReleaseAsset *UpdaterAsset(const Release &release, bool windows);

} // namespace infinity::core::update
