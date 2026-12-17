#include "core/update/LatestReleases.h"

#include <fstream>
#include <sstream>

#include "core/log/Log.h"

namespace infinity::core::update {

LatestReleases::LatestReleases(SourceFor source_for, std::filesystem::path cache_dir, std::chrono::seconds fresh)
    : source_for_(std::move(source_for)), cache_dir_(std::move(cache_dir)), fresh_(fresh) {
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
        queue_.emplace_back(repo, again);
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
        const auto [repo, again] = queue_.front();
        queue_.pop_front();
        busy_ = true;
        lock.unlock();
        // asked lately: that answer; else GitHub, which may refuse (offline, its rate limit): the last answer then
        bool kept = false;
        std::optional<Release> latest = again ? std::nullopt : Kept(repo, true);
        if (latest) {
            kept = true;
        } else {
            std::unique_ptr<IReleaseSource> source = source_for_(repo);
            if (source) latest = source->Latest();
            if (latest) {
                Keep(repo, *latest);
                log::Info("recomp updates: {} is at {}", repo, latest->version);
            } else if ((latest = Kept(repo, false))) {
                kept = true;
                log::Info("recomp updates: {} could not be asked; its last answer: {}", repo, latest->version);
            } else {
                log::Info("recomp updates: {} could not be asked", repo);
            }
        }
        lock.lock();
        LatestSnapshot &s = known_[repo];
        s.phase = latest ? LatestSnapshot::Phase::Known : LatestSnapshot::Phase::Failed;
        s.release = std::move(latest);
        s.kept = kept;
        s.revision = ++revision_;
        busy_ = false;
        idle_.notify_all();
    }
}

std::filesystem::path LatestReleases::KeptFile(const std::string &repo) const {
    std::string name = repo;
    for (char &c : name)
        if (c == '/' || c == '\\' || c == ':') c = '_';
    return cache_dir_ / (name + ".json");
}

std::optional<Release> LatestReleases::Kept(const std::string &repo, bool fresh_only) const {
    if (cache_dir_.empty()) return std::nullopt;
    const std::filesystem::path file = KeptFile(repo);
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    if (ec) return std::nullopt;
    if (fresh_only && std::filesystem::file_time_type::clock::now() - written > fresh_) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return ParseGitHubRelease(text.str());
}

void LatestReleases::Keep(const std::string &repo, const Release &release) const {
    if (cache_dir_.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(cache_dir_, ec);
    std::ofstream(KeptFile(repo), std::ios::binary | std::ios::trunc) << GitHubReleaseJson(release);
}
} // namespace infinity::core::update
