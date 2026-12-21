#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/update/Releases.h"

namespace infinity::core::update {

enum class AskPhase { Idle, Checking, Known, Failed };

// The latest release of a repository, as far as it was asked.
struct LatestSnapshot {
    using Phase = AskPhase;
    Phase phase = Phase::Idle;
    std::optional<Release> release; // Known: the latest published one (none: the repository has no release)
    bool kept = false;              // Known from the answer kept on disk (GitHub refused, or it was asked lately)
    uint64_t revision = 0;
};

// Every release of a repository (its newest first, pre-releases marked), as far as it was asked.
struct ReleaseListSnapshot {
    using Phase = AskPhase;
    Phase phase = Phase::Idle;
    std::vector<Release> releases;
    bool kept = false;
    uint64_t revision = 0;
};

// The release a player is offered: the latest, or with pre_releases a newer pre-release of the list. A finished version
// newer than every pre-release is the one again. Nothing while the latest is not known.
std::optional<Release> OfferedRelease(const LatestSnapshot &latest, const ReleaseListSnapshot &list, bool pre_releases);

// The releases of the recomps' repositories, asked when the player (or a page) wants them. Each answer is kept on disk:
// one younger than `fresh` is used without asking GitHub (its anonymous limit is 60 requests an hour), and an older one
// stands in when GitHub refuses. Nothing is asked on its own.
class ILatestReleases {
  public:
    virtual ~ILatestReleases() = default;
    // Asks GitHub in the background; again only when `again` (a check the player asked for), else once.
    // at_least: a version known to be out (the game library names it). A kept answer older than it is not used: GitHub
    // is asked, also when that answer is already shown.
    virtual void Ask(const std::string &repo, bool again = false, const std::string &at_least = "") = 0;
    virtual LatestSnapshot Snapshot(const std::string &repo) const = 0;
    // The same for the whole list (a version the player picks).
    virtual void AskList(const std::string &repo, bool again = false) = 0;
    virtual ReleaseListSnapshot ListSnapshot(const std::string &repo) const = 0;
    // The release of a version the player typed, from GitHub's pages (not its API, whose limit may be spent); asked
    // every time. Known with no release: there is no such version.
    virtual void AskTagged(const std::string &repo, const std::string &version) = 0;
    virtual LatestSnapshot TaggedSnapshot(const std::string &repo) const = 0;
};

// One thread asks, a question at a time.
class LatestReleases final : public ILatestReleases {
  public:
    using SourceFor = std::function<std::unique_ptr<IReleaseSource>(const std::string &repo)>;
    // source_for: GitHub's by default. cache_dir: where answers are kept ("": nowhere).
    explicit LatestReleases(SourceFor source_for = {}, std::filesystem::path cache_dir = {},
                            std::chrono::seconds fresh = std::chrono::hours(6));
    ~LatestReleases() override;
    LatestReleases(const LatestReleases &) = delete;
    LatestReleases &operator=(const LatestReleases &) = delete;

    void Ask(const std::string &repo, bool again = false, const std::string &at_least = "") override;
    LatestSnapshot Snapshot(const std::string &repo) const override;
    void AskList(const std::string &repo, bool again = false) override;
    ReleaseListSnapshot ListSnapshot(const std::string &repo) const override;
    void AskTagged(const std::string &repo, const std::string &version) override;
    LatestSnapshot TaggedSnapshot(const std::string &repo) const override;
    // Blocks until nothing is waiting or being asked (tests).
    void Wait() const;

  private:
    struct Job {
        std::string repo;
        bool again = false, list = false;
        std::string version;  // a typed one: AskTagged
        std::string at_least; // a version known to be out: a kept answer older than it is not used
    };
    // Whether to ask: not while asking, and once unless again. Marks the question as being asked.
    template <typename Snapshot> bool Queue(Snapshot &s, const Job &job);
    void Work();
    void AskLatest(const Job &job);
    void AskAll(const Job &job);
    void AskVersion(const Job &job);
    std::filesystem::path KeptFile(const std::string &repo, bool list) const;
    // The kept answer's text; fresh_only: only one younger than fresh_
    std::optional<std::string> Kept(const std::string &repo, bool list, bool fresh_only) const;
    void Keep(const std::string &repo, bool list, const std::string &text) const;

    SourceFor source_for_;
    std::filesystem::path cache_dir_;
    std::chrono::seconds fresh_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, idle_;
    std::map<std::string, LatestSnapshot> known_;
    std::map<std::string, ReleaseListSnapshot> lists_;
    std::map<std::string, LatestSnapshot> tagged_;
    std::deque<Job> queue_;
    bool busy_ = false, stop_ = false;
    uint64_t revision_ = 0;
    std::thread worker_;
};

} // namespace infinity::core::update
