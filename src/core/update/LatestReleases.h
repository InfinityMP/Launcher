#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/update/Releases.h"

namespace infinity::core::update {

// The latest release of a repository, as far as it was asked.
struct LatestSnapshot {
    enum class Phase { Idle, Checking, Known, Failed };
    Phase phase = Phase::Idle;
    std::optional<Release> release; // Known: the latest published one (none: the repository has no release)
    uint64_t revision = 0;
};

// The latest releases of the recomps' repositories, asked when the player (or a page) wants them; each answer kept
// until asked again. Nothing is asked on its own.
class ILatestReleases {
  public:
    virtual ~ILatestReleases() = default;
    // Asks GitHub in the background; again only when `again` (a check the player asked for), else once.
    virtual void Ask(const std::string &repo, bool again = false) = 0;
    virtual LatestSnapshot Snapshot(const std::string &repo) const = 0;
};

// One thread asks, a repository at a time.
class LatestReleases final : public ILatestReleases {
  public:
    using SourceFor = std::function<std::unique_ptr<IReleaseSource>(const std::string &repo)>;
    // source_for: GitHub's by default.
    explicit LatestReleases(SourceFor source_for = {});
    ~LatestReleases() override;
    LatestReleases(const LatestReleases &) = delete;
    LatestReleases &operator=(const LatestReleases &) = delete;

    void Ask(const std::string &repo, bool again = false) override;
    LatestSnapshot Snapshot(const std::string &repo) const override;
    // Blocks until nothing is waiting or being asked (tests).
    void Wait() const;

  private:
    void Work();

    SourceFor source_for_;
    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, idle_;
    std::map<std::string, LatestSnapshot> known_;
    std::deque<std::string> queue_;
    bool busy_ = false, stop_ = false;
    uint64_t revision_ = 0;
    std::thread worker_;
};

} // namespace infinity::core::update
