#include "core/online/ServerDirectory.h"

#include <chrono>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

constexpr size_t kMaxBytes = 1024 * 1024;

// http(s)://host[:port], nothing after it (what the mods take as a seat server)
bool Endpoint(const std::string &url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return false;
    const std::string s = url.substr(0, scheme);
    if (s != "https" && s != "http") return false;
    const std::string rest = url.substr(scheme + 3);
    return !rest.empty() && rest.find_first_of("/?#@ ") == std::string::npos;
}

} // namespace

std::vector<ServerListing> ParseListings(std::string_view text) {
    std::vector<ServerListing> out;
    const json::Doc doc(text);
    yyjson_val *items = json::Get(doc.Root(), "items");
    if (!yyjson_is_arr(items)) return out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(items, i, n, v) {
        ServerListing s;
        s.address = json::Str(v, "endpoint");
        if (!Endpoint(s.address)) continue;
        s.name = json::Str(v, "name");
        s.identity = json::Str(v, "identity");
        s.region = json::Str(v, "region");
        s.version = json::Str(v, "version");
        s.official = json::Bool(v, "official");
        s.up = true; // listed: it announced itself lately
        s.players = static_cast<int>(json::Num(v, "players"));
        s.capacity = static_cast<int>(json::Num(v, "capacity"));
        s.queued = static_cast<int>(json::Num(json::Get(v, "meta"), "queued"));
        const double lobby = json::Num(json::Get(v, "meta"), "lobbyPort");
        if (lobby >= 1 && lobby <= 65535) s.lobby_port = static_cast<int>(lobby);
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<std::string> ParseRecordsServer(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *said = json::Get(doc.Root(), "records");
    if (!yyjson_is_str(said)) return std::nullopt;
    std::string url = json::Str(said);
    if (!url.empty() && !(url.starts_with("https://") && Endpoint(url))) return std::nullopt;
    return url;
}

BeholderDirectory::BeholderDirectory(const IEndpoints &endpoints) : endpoints_(endpoints) {
    worker_ = std::thread([this] { Work(); });
}

BeholderDirectory::~BeholderDirectory() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

std::vector<ServerListing> BeholderDirectory::Servers(const std::string &game) {
    std::lock_guard lock(mutex_);
    if (wanted_.insert(game).second) {
        news_ = true;
        wake_.notify_all();
    }
    const auto it = lists_.find(game);
    return it == lists_.end() ? std::vector<ServerListing>{} : it->second;
}

std::optional<std::string> BeholderDirectory::Records(const std::string &game) {
    Servers(game); // asked for with its servers
    std::lock_guard lock(mutex_);
    const auto it = records_.find(game);
    return it == records_.end() ? std::nullopt : std::optional(it->second);
}

uint64_t BeholderDirectory::Revision() const {
    std::lock_guard lock(mutex_);
    return revision_;
}

void BeholderDirectory::Work() {
    for (;;) {
        std::set<std::string> games;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::minutes(2), [this] { return stop_ || news_; });
            if (stop_) return;
            news_ = false;
            games = wanted_;
        }
        const std::string beholder = endpoints_.Beholder();
        for (const std::string &game : games) {
            std::string body;
            int status = 0;
            system::HttpStreamHandlers h;
            h.allow_http = beholder.starts_with("http://"); // the player's own, on their network: never https down to http
            h.on_response = [&](int s, uint64_t length) {
                status = s;
                return s == 200 && length <= kMaxBytes;
            };
            h.on_data = [&](const char *data, size_t size) {
                if (body.size() + size > kMaxBytes) return false;
                body.append(data, size);
                return true;
            };
            system::HttpGetStream(beholder + "/v2/" + game + "/listings", 0, h);
            if (status != 200) {
                log::Info("servers: {} for {} answered {}", beholder, game, status);
                continue;
            }
            auto list = ParseListings(body);
            auto records = ParseRecordsServer(body);
            std::lock_guard lock(mutex_);
            lists_[game] = std::move(list);
            if (records) records_[game] = std::move(*records); // not said: what was known stays
            ++revision_;
        }
    }
}

} // namespace infinity::core::online