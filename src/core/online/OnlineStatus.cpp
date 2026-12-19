#include "core/online/OnlineStatus.h"

#include <chrono>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

constexpr auto kEvery = std::chrono::seconds(20);
constexpr auto kSignedOutEvery = std::chrono::seconds(3);

int Int(yyjson_val *obj, const char *key) { return static_cast<int>(json::Num(obj, key, 0)); }

} // namespace

std::optional<std::map<std::string, GameOnline, std::less<>>> ParseStatus(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *games = json::Get(doc.Root(), "games");
    if (!yyjson_is_arr(games)) return std::nullopt;
    std::map<std::string, GameOnline, std::less<>> out;
    size_t i, n;
    yyjson_val *g;
    yyjson_arr_foreach(games, i, n, g) {
        GameOnline game;
        game.id = json::Str(g, "id");
        if (game.id.empty()) continue;
        game.title = json::Str(g, "title");
        game.state = json::Str(g, "state");
        game.players = Int(g, "players");
        size_t j, m;
        yyjson_val *s;
        yyjson_val *servers = json::Get(g, "servers");
        if (yyjson_is_arr(servers)) {
            yyjson_arr_foreach(servers, j, m, s) {
                ServerListing l;
                l.name = json::Str(s, "name");
                l.address = json::Str(s, "address");
                l.region = json::Str(s, "region");
                l.version = json::Str(s, "version");
                l.official = json::Bool(s, "official");
                l.up = json::Bool(s, "up");
                l.players = Int(s, "players"), l.capacity = Int(s, "capacity"), l.queued = Int(s, "queued");
                if (!l.address.empty()) game.servers.push_back(std::move(l));
            }
        }
        out[game.id] = std::move(game);
    }
    return out;
}

PortalStatusPoller::PortalStatusPoller(Source source) : source_(std::move(source)), worker_([this] { Work(); }) {}

PortalStatusPoller::~PortalStatusPoller() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

OnlineSnapshot PortalStatusPoller::Snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

void PortalStatusPoller::Work() {
    for (;;) {
        const PortalResult<std::string> answer = source_();
        const bool signed_out = answer.error == kNotSignedIn;
        auto games = answer.value ? ParseStatus(*answer.value) : std::nullopt;
        std::unique_lock lock(mutex_);
        if (!games && !signed_out && !failing_) log::Warning("online: no status ({} {})", answer.status, answer.error); // once, until it answers again
        failing_ = !games && !signed_out;
        if (games) {
            snapshot_.known = true;
            snapshot_.games = std::move(*games);
            ++snapshot_.revision;
        } else if (signed_out && snapshot_.known) { // the last counts would only grow old
            snapshot_.known = false;
            snapshot_.games.clear();
            ++snapshot_.revision;
        }
        if (wake_.wait_for(lock, signed_out ? kSignedOutEvery : kEvery, [this] { return stop_; })) return;
    }
}

} // namespace infinity::core::online