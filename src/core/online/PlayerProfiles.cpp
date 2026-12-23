#include "core/online/PlayerProfiles.h"

#include <algorithm>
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

PortalResult<Profile> IdentityProfileSource::PlayerProfile(const std::string &name) {
    const identity::ApiResult<identity::PlayerCard> r = players_.Player(name);
    PortalResult<Profile> out;
    out.status = r.status.status;
    out.error = r.status.code;
    if (r.status.Ok()) out.value = FromCard(r.value);
    return out;
}

PortalResult<Profile> ProfileWithNumbers::PlayerProfile(const std::string &name) {
    PortalResult<Profile> r = social_.PlayerProfile(name);
    if (!r.value) return r;
    // the player's own numbers by their name as registered, so the portal is never asked for its own profile
    const std::string known = name.empty() ? r.value->name : name;
    if (const PortalResult<Profile> numbers = portal_.PlayerProfile(known); numbers.value) {
        r.value->stats = numbers.value->stats, r.value->ranked = numbers.value->ranked;
        AddTracks(*r.value, known);
    }
    if (careers_) AddCareers(*r.value, known);
    return r;
}

void ProfileWithNumbers::AddCareers(Profile &p, const std::string &name) {
    for (GameStats &own : careers_->Careers(name)) {
        const auto it = std::find_if(p.stats.begin(), p.stats.end(), [&](const GameStats &s) { return s.game == own.game; });
        if (it == p.stats.end()) p.stats.push_back(std::move(own));
        else own.title = it->title, *it = std::move(own);
    }
}

// The player's times, with their place in each game; a game they have times in and no place is one of theirs too. A
// fighting game's mastery the same way: one with points is theirs.
void ProfileWithNumbers::AddTracks(Profile &p, const std::string &name) {
    for (const std::string &game : track_games_) {
        PortalResult<GameStats> r = portal_.PlayerGame(game, name);
        if (!r.value) continue;
        GameStats &got = *r.value;
        const auto it = std::find_if(p.stats.begin(), p.stats.end(), [&](const GameStats &s) { return s.game == game; });
        if (it != p.stats.end()) {
            if (got.tracks) it->tracks = std::move(got.tracks);
            if (got.mastery) it->mastery = std::move(got.mastery), it->rank = got.rank, it->of = got.of, it->at = got.at;
        } else if (got.rank > 0 || (got.tracks && !got.tracks->empty()) || (got.mastery && got.mastery->points > 0)) {
            got.game = game;
            p.stats.push_back(std::move(got));
        }
    }
}

Profile IdentityProfileSource::FromCard(const identity::PlayerCard &card) {
    using State = identity::FriendEntry::State;
    Profile p;
    p.name = card.name, p.avatar = card.avatar_url, p.relation = card.relation;
    p.online = card.online == 1;
    if (card.playing) p.playing_game = card.game, p.playing_title = card.game_name.empty() ? card.game : card.game_name;
    p.friends_visible = card.friends_shown;
    const bool own = card.relation == "owner";
    for (const identity::FriendEntry &f : card.friends) {
        ProfileFriend pf;
        pf.name = f.name, pf.avatar = f.avatar_url;
        if (own) { // only the player's own list says where each friend is
            pf.state = f.state == State::Playing ? "playing" : f.state == State::Online ? "online" : "offline";
            pf.game = f.game, pf.game_name = f.game_name;
        }
        p.friends.push_back(std::move(pf));
    }
    return p;
}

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

ProfileCache::ProfileCache(IProfileSource &source) : source_(source) { worker_ = std::thread([this] { Work(); }); }

ProfileCache::~ProfileCache() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

ProfileCache::Entry &ProfileCache::Find(const std::string &name) {
    const auto [it, added] = players_.try_emplace(Key(name));
    if (added) kick_ = true, wake_.notify_all();
    return it->second;
}

ProfileSnapshot ProfileCache::Snapshot(const std::string &name) {
    std::lock_guard lock(mutex_);
    return Find(name).snap;
}

void ProfileCache::Refresh(const std::string &name) {
    std::lock_guard lock(mutex_);
    Entry &e = Find(name);
    if (e.due || Clock::now() - e.fetched_at < kRefreshAfter) return;
    e.due = true;
    kick_ = true;
    wake_.notify_all();
}

void ProfileCache::Work() {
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
        PortalResult<Profile> r = source_.PlayerProfile(name);
        std::lock_guard lock(mutex_);
        if (stop_) return;
        Entry &e = players_[name];
        const auto now = Clock::now();
        e.fetched_at = now;
        // over the limit, or the sign-in ended and is being made again: again in a moment, still loading
        if (r.status == 429 || (r.status == 401 && r.error == "PRESENCE_NOT_FOUND")) {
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
