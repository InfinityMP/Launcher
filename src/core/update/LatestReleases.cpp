#include "core/update/LatestReleases.h"

#include "core/log/Log.h"

namespace infinity::core::update {

LatestReleases::LatestReleases(SourceFor source_for) : source_for_(std::move(source_for)) {
    if (!source_for_) source_for_ = [](const std::string &repo) { return std::make_unique<GitHubReleases>(repo); };
    worker_ = std::thread([this] { Work(); });
}

LatestReleases::~LatestReleases() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void LatestReleases::Ask(const std::string &repo, bool again) {
    if (repo.empty()) return;
    {
        std::lock_guard lock(mutex_);
        LatestSnapshot &s = known_[repo];
        if (s.phase == LatestSnapshot::Phase::Checking) return;
        if (s.phase != LatestSnapshot::Phase::Idle && !again) return;
        s.phase = LatestSnapshot::Phase::Checking;
        s.revision = ++revision_;
        queue_.push_back(repo);
    }
    wake_.notify_all();
}

LatestSnapshot LatestReleases::Snapshot(const std::string &repo) const {
    std::lock_guard lock(mutex_);
    const auto it = known_.find(repo);
    return it == known_.end() ? LatestSnapshot{} : it->second;
}

void LatestReleases::Wait() const {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return queue_.empty() && !busy_; });
}

void LatestReleases::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || !queue_.empty(); });
        if (stop_) return;
        const std::string repo = queue_.front();
        queue_.pop_front();
        busy_ = true;
        lock.unlock();
        // GitHub may refuse (offline, its rate limit): Failed, asked again when the player checks
        std::optional<Release> latest;
        std::unique_ptr<IReleaseSource> source = source_for_(repo);
        if (source) latest = source->Latest();
        if (latest) log::Info("recomp updates: {} is at {}", repo, latest->version);
        else log::Info("recomp updates: {} could not be asked", repo);
        lock.lock();
        LatestSnapshot &s = known_[repo];
        s.phase = latest ? LatestSnapshot::Phase::Known : LatestSnapshot::Phase::Failed;
        s.release = std::move(latest);
        s.revision = ++revision_;
        busy_ = false;
        idle_.notify_all();
    }
}

} // namespace infinity::core::update
