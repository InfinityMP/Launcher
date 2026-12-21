#include "core/update/LatestReleases.h"

#include <fstream>
#include <sstream>

#include "core/log/Log.h"

namespace infinity::core::update {

std::optional<Release> OfferedRelease(const LatestSnapshot &latest, const ReleaseListSnapshot &list, bool pre_releases) {
    std::optional<Release> offered = latest.release;
    if (!offered || !pre_releases) return offered;
    for (const Release &r : list.releases)
        if (r.prerelease && CompareVersions(r.version, offered->version) > 0) offered = r;
    return offered;
}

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

template <typename Snapshot> bool LatestReleases::Queue(Snapshot &s, const Job &job) {
    if (s.phase == AskPhase::Checking) return false;
    if (s.phase != AskPhase::Idle && !job.again) return false;
    s.phase = AskPhase::Checking;
    s.revision = ++revision_;
    queue_.push_back(job);
    return true;
}

void LatestReleases::Ask(const std::string &repo, bool again, const std::string &at_least) {
    if (repo.empty()) return;
    bool queued;
    {
        std::lock_guard lock(mutex_);
        LatestSnapshot &s = known_[repo];
        // shown from the disk, older than a version known to be out: GitHub again
        if (!at_least.empty() && s.phase == AskPhase::Known && s.kept && (!s.release || CompareVersions(s.release->version, at_least) < 0))
            again = true;
        const Job job{repo, again, false, {}, at_least};
        queued = Queue(s, job);
    }
    if (queued) wake_.notify_all();
}

void LatestReleases::AskList(const std::string &repo, bool again) {
    if (repo.empty()) return;
    bool queued;
    {
        std::lock_guard lock(mutex_);
        queued = Queue(lists_[repo], Job{repo, again, true, {}, {}});
    }
    if (queued) wake_.notify_all();
}

void LatestReleases::AskTagged(const std::string &repo, const std::string &version) {
    if (repo.empty() || version.empty()) return;
    bool queued;
    {
        std::lock_guard lock(mutex_);
        const Job job{repo, true, false, version, {}};
        queued = Queue(tagged_[repo], job);
    }
    if (queued) wake_.notify_all();
}

LatestSnapshot LatestReleases::TaggedSnapshot(const std::string &repo) const {
    std::lock_guard lock(mutex_);
    const auto it = tagged_.find(repo);
    return it == tagged_.end() ? LatestSnapshot{} : it->second;
}

LatestSnapshot LatestReleases::Snapshot(const std::string &repo) const {
    std::lock_guard lock(mutex_);
    const auto it = known_.find(repo);
    return it == known_.end() ? LatestSnapshot{} : it->second;
}

ReleaseListSnapshot LatestReleases::ListSnapshot(const std::string &repo) const {
    std::lock_guard lock(mutex_);
    const auto it = lists_.find(repo);
    return it == lists_.end() ? ReleaseListSnapshot{} : it->second;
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
        const Job job = queue_.front();
        queue_.pop_front();
        busy_ = true;
        lock.unlock();
        if (!job.version.empty()) AskVersion(job);
        else if (job.list) AskAll(job);
        else AskLatest(job);
        lock.lock();
        busy_ = false;
        idle_.notify_all();
    }
}

// Asked lately: that answer; else GitHub, which may refuse (offline, its rate limit): the last answer then.
void LatestReleases::AskLatest(const Job &job) {
    bool kept = false;
    std::optional<Release> latest;
    if (!job.again)
        if (const auto text = Kept(job.repo, false, true)) {
            latest = ParseGitHubRelease(*text);
            if (latest && !job.at_least.empty() && CompareVersions(latest->version, job.at_least) < 0) latest.reset(); // out of date
            kept = latest.has_value();
        }
    if (!latest) {
        std::unique_ptr<IReleaseSource> source = source_for_(job.repo);
        if (source) latest = source->Latest();
        if (latest) {
            Keep(job.repo, false, GitHubReleaseJson(*latest));
            log::Info("recomp updates: {} is at {}", job.repo, latest->version);
        } else if (const auto text = Kept(job.repo, false, false); text && (latest = ParseGitHubRelease(*text))) {
            kept = true;
            log::Info("recomp updates: {} could not be asked; its last answer: {}", job.repo, latest->version);
        } else {
            log::Info("recomp updates: {} could not be asked", job.repo);
        }
    }
    std::lock_guard lock(mutex_);
    LatestSnapshot &s = known_[job.repo];
    s.phase = latest ? AskPhase::Known : AskPhase::Failed;
    s.release = std::move(latest);
    s.kept = kept;
    s.revision = ++revision_;
}

void LatestReleases::AskAll(const Job &job) {
    bool kept = false;
    std::optional<std::vector<Release>> all;
    if (!job.again)
        if (const auto text = Kept(job.repo, true, true)) all = ParseGitHubReleases(*text), kept = all.has_value();
    if (!all) {
        std::unique_ptr<IReleaseSource> source = source_for_(job.repo);
        if (source) all = source->All();
        if (all) {
            Keep(job.repo, true, GitHubReleasesJson(*all));
            log::Info("recomp versions: {} has {} release(s)", job.repo, all->size());
        } else if (const auto text = Kept(job.repo, true, false); text && (all = ParseGitHubReleases(*text))) {
            kept = true;
        } else {
            log::Info("recomp versions: {} could not be asked", job.repo);
        }
    }
    std::lock_guard lock(mutex_);
    ReleaseListSnapshot &s = lists_[job.repo];
    s.phase = all ? AskPhase::Known : AskPhase::Failed;
    s.releases = all ? std::move(*all) : std::vector<Release>{};
    s.kept = kept;
    s.revision = ++revision_;
}

// A typed version: GitHub's pages answer whether it is released (Known, its release or none); Failed: not asked.
void LatestReleases::AskVersion(const Job &job) {
    std::unique_ptr<IReleaseSource> source = source_for_(job.repo);
    std::optional<Release> found = source ? source->Tagged(job.version) : std::nullopt;
    log::Info("recomp versions: {} {} {}", job.repo, job.version, found ? "found" : "not found");
    std::lock_guard lock(mutex_);
    LatestSnapshot &s = tagged_[job.repo];
    s.phase = AskPhase::Known;
    s.release = std::move(found);
    s.kept = false;
    s.revision = ++revision_;
}

std::filesystem::path LatestReleases::KeptFile(const std::string &repo, bool list) const {
    std::string name = repo;
    for (char &c : name)
        if (c == '/' || c == '\\' || c == ':') c = '_';
    return cache_dir_ / (name + (list ? ".all.json" : ".json"));
}

std::optional<std::string> LatestReleases::Kept(const std::string &repo, bool list, bool fresh_only) const {
    if (cache_dir_.empty()) return std::nullopt;
    const std::filesystem::path file = KeptFile(repo, list);
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    if (ec) return std::nullopt;
    if (fresh_only && std::filesystem::file_time_type::clock::now() - written > fresh_) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void LatestReleases::Keep(const std::string &repo, bool list, const std::string &text) const {
    if (cache_dir_.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(cache_dir_, ec);
    std::ofstream(KeptFile(repo, list), std::ios::binary | std::ios::trunc) << text;
}

} // namespace infinity::core::update
