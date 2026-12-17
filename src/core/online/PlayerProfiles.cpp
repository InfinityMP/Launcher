#include "core/online/PlayerProfiles.h"

#include <cctype>

namespace infinity::core::online {

namespace {

constexpr auto kOtherEvery = std::chrono::seconds(3);   // the portal's limit on other players' profiles
constexpr auto kRefreshAfter = std::chrono::seconds(10); // its answers are good for 10 s
constexpr auto kBusyRetry = std::chrono::seconds(5);     // after a 429

std::string Key(const std::string &name) {
    std::string key = name;
    for (char &c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return key;
}

} // namespace

ProfileSnapshot::Problem ProfileProblem(int status, const std::string &error) {
    using Problem = ProfileSnapshot::Problem;
    if (error == "NOT_SIGNED_IN" || status == 401) return Problem::SignedOut;
    if (status == 0) return Problem::Offline;
    if (status == 404) return Problem::NotFound;
    return Problem::Unavailable;
}

std::vector<GameNumbers> NumbersByGame(const Profile &p) {
    std::vector<GameNumbers> out;
    auto find = [&](const std::string &game, const std::string &title) -> GameNumbers & {
        for (GameNumbers &g : out)
            if (g.game == game) return g;
        out.push_back({game, title, nullptr, nullptr});
        return out.back();
    };
    for (const GameStats &s : p.stats) find(s.game, s.title).board = &s;
    for (const RankedGame &r : p.ranked)
        if (!r.modes.empty()) find(r.game, r.title).ranked = &r;
    return out;
}

PortalProfiles::PortalProfiles(IPortalApi &api) : api_(api) { worker_ = std::thread([this] { Work(); }); }

PortalProfiles::~PortalProfiles() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

PortalProfiles::Entry &PortalProfiles::Find(const std::string &name) {
    const auto [it, added] = players_.try_emplace(Key(name));
    if (added) kick_ = true, wake_.notify_all();
    return it->second;
}

ProfileSnapshot PortalProfiles::Snapshot(const std::string &name) {
    std::lock_guard lock(mutex_);
    return Find(name).snap;
}

void PortalProfiles::Refresh(const std::string &name) {
    std::lock_guard lock(mutex_);
    Entry &e = Find(name);
    if (e.due || Clock::now() - e.fetched_at < kRefreshAfter) return;
    e.due = true;
    kick_ = true;
    wake_.notify_all();
}

void PortalProfiles::Work() {
    for (;;) {
        std::string name;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_ || kick_; });
            if (stop_) return;
            kick_ = false;
            const auto now = Clock::now();
            // the player's own first ("" sorts first), another player's when the portal's limit allows
            for (auto &[key, e] : players_) {
                if (!e.due || now < e.retry_at || (!key.empty() && now - other_at_ < kOtherEvery)) continue;
                name = key;
                e.due = false;
                if (!key.empty()) other_at_ = now;
                kick_ = true; // look again at once: another may be due
                break;
            }
            if (!kick_) continue;
        }
        PortalResult<Profile> r = api_.PlayerProfile(name);
        std::lock_guard lock(mutex_);
        if (stop_) return;
        Entry &e = players_[name];
        const auto now = Clock::now();
        e.fetched_at = now;
        if (r.status == 429) { // over the portal's limit: again in a moment, still loading
            e.due = true;
            e.retry_at = now + kBusyRetry;
            continue;
        }
        e.snap.loading = false;
        if (r.value) {
            e.snap.profile = std::move(r.value);
            e.snap.problem = ProfileSnapshot::Problem::None;
        } else {
            e.snap.problem = ProfileProblem(r.status, r.error);
            if (e.snap.problem == ProfileSnapshot::Problem::NotFound) e.snap.profile.reset();
        }
        ++e.snap.revision;
    }
}

} // namespace infinity::core::online
