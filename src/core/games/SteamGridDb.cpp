#include "core/games/SteamGridDb.h"

#include <algorithm>
#include <cctype>
#include <ctime>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

namespace infinity::core::games {

namespace {

constexpr const char *kApi = "https://www.steamgriddb.com/api/v2/";
constexpr auto kKeep = std::chrono::minutes(10);
constexpr size_t kPerMinute = 40, kKept = 64;
constexpr size_t kMaxAnswer = 4 * 1024 * 1024;
constexpr int64_t kMaxPixels = 6'000'000;

std::string Encode(std::string_view s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '-' || c == '_' || c == '.' || c == '~') out += c;
        else out += '%', out += kHex[u >> 4], out += kHex[u & 15];
    }
    return out;
}

int Int(yyjson_val *obj, const char *key) {
    yyjson_val *v = json::Get(obj, key);
    return yyjson_is_int(v) ? static_cast<int>(yyjson_get_sint(v)) : 0;
}

int YearOf(int64_t seconds) {
    if (seconds <= 0) return 0;
    const auto at = static_cast<std::time_t>(seconds);
    const std::tm *utc = std::gmtime(&at);
    return utc ? utc->tm_year + 1900 : 0;
}

yyjson_val *Data(const json::Doc &doc) {
    yyjson_val *data = json::Bool(doc.Root(), "success") ? json::Get(doc.Root(), "data") : nullptr;
    return yyjson_is_arr(data) ? data : nullptr;
}

std::string ErrorOf(int status) { return status == 429 ? "busy" : status == 401 || status == 403 ? "key" : "net"; }

SteamGridDb::Fetch WithKey(const std::string &key) {
    return [key](const std::string &url) {
        SteamGridDb::Answer answer;
        system::HttpStreamHandlers h;
        h.headers = {"Accept: application/json", "Authorization: Bearer " + key};
        h.patience = 20;
        h.on_response = [&](int status, uint64_t length) {
            answer.status = status;
            return status == 200 && length <= kMaxAnswer;
        };
        h.on_data = [&](const char *data, size_t size) {
            if (answer.body.size() + size > kMaxAnswer) return false;
            answer.body.append(data, size);
            return true;
        };
        const auto r = system::HttpGetStream(url, 0, h);
        if (answer.status == 200 && r.aborted) answer = {};
        if (answer.status != 200) log::Warning("steamgriddb: {} not read ({} {})", url, answer.status, r.error);
        return answer;
    };
}

} // namespace

const char *ArtPartName(ArtPart part) {
    switch (part) {
    case ArtPart::Cover: return "cover";
    case ArtPart::Square: return "square";
    case ArtPart::Hero: return "hero";
    case ArtPart::Logo: break;
    }
    return "logo";
}

std::string SteamGridDbSearchUrl(std::string_view name) {
    std::string term(name);
    std::replace(term.begin(), term.end(), '/', ' '); // it is a part of the address's path
    return std::string(kApi) + "search/autocomplete/" + Encode(term);
}

std::string SteamGridDbPicturesUrl(int game, ArtPart part, int page) {
    const char *kind = part == ArtPart::Hero ? "heroes" : part == ArtPart::Logo ? "logos" : "grids";
    std::string url = std::string(kApi) + kind + "/game/" + std::to_string(game) + "?types=static&nsfw=false&humor=false&page=" + std::to_string(std::max(page, 0));
    switch (part) {
    case ArtPart::Cover: return url + "&mimes=image/png,image/jpeg&dimensions=600x900";
    case ArtPart::Square: return url + "&mimes=image/png,image/jpeg&dimensions=512x512,1024x1024";
    case ArtPart::Hero: return url + "&mimes=image/png,image/jpeg&dimensions=1920x620,1600x650";
    case ArtPart::Logo: break;
    }
    return url + "&mimes=image/png";
}

bool IsSteamGridDbPicture(std::string_view url) {
    static constexpr std::string_view kScheme = "https://", kDomain = ".steamgriddb.com";
    if (!url.starts_with(kScheme) || url.find_first_of("?#@\\") != std::string_view::npos || url.find("..") != std::string_view::npos) return false;
    url.remove_prefix(kScheme.size());
    const size_t slash = url.find('/');
    if (slash == std::string_view::npos) return false;
    const std::string_view host = url.substr(0, slash);
    if (!host.ends_with(kDomain) || !std::all_of(host.begin(), host.end(), [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-'; })) return false;
    return url.ends_with(".png") || url.ends_with(".jpg") || url.ends_with(".jpeg");
}

bool ParseSteamGridDbGames(std::string_view text, ArtGames &out) {
    const json::Doc doc(text);
    yyjson_val *data = Data(doc);
    if (!data) return false;
    out.games.clear();
    size_t i, n;
    yyjson_val *g;
    yyjson_arr_foreach(data, i, n, g) {
        ArtGame game{Int(g, "id"), json::Str(g, "name"), YearOf(static_cast<int64_t>(json::U64(g, "release_date")))};
        if (game.id > 0 && !game.name.empty()) out.games.push_back(std::move(game));
    }
    return true;
}

bool ParseSteamGridDbPictures(std::string_view text, ArtPictures &out) {
    const json::Doc doc(text);
    yyjson_val *data = Data(doc);
    if (!data) return false;
    const int total = Int(doc.Root(), "total"), limit = Int(doc.Root(), "limit");
    out.pages = total > 0 && limit > 0 ? (total + limit - 1) / limit : 1;
    out.pictures.clear();
    size_t i, n;
    yyjson_val *p;
    yyjson_arr_foreach(data, i, n, p) {
        ArtPicture picture{Int(p, "id"), json::Str(p, "url"), json::Str(p, "thumb"), json::Str(json::Get(p, "author"), "name"), Int(p, "width"), Int(p, "height")};
        if (json::Bool(p, "nsfw") || json::Bool(p, "humor") || json::Bool(p, "epilepsy")) continue;
        if (picture.id <= 0 || picture.width <= 0 || picture.height <= 0 || int64_t{picture.width} * picture.height > kMaxPixels) continue;
        if (!IsSteamGridDbPicture(picture.url) || !IsSteamGridDbPicture(picture.thumb)) continue;
        out.pictures.push_back(std::move(picture));
    }
    return true;
}

SteamGridDb::SteamGridDb(std::string key, Fetch fetch)
    : available_(!key.empty()), fetch_(fetch ? std::move(fetch) : WithKey(key)), worker_([this] { Work(); }) {}

SteamGridDb::~SteamGridDb() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void SteamGridDb::Search(const std::string &name) {
    {
        std::lock_guard lock(mutex_);
        ++search_seq_;
        search_.reset();
        found_ = {};
        found_.search = name;
        if (!available_ || name.empty()) return;
        found_.state = ArtState::Loading;
        search_ = name;
    }
    wake_.notify_one();
}

ArtGames SteamGridDb::Found() const {
    std::lock_guard lock(mutex_);
    return found_;
}

void SteamGridDb::Look(int game, ArtPart part, int page) {
    {
        std::lock_guard lock(mutex_);
        ++look_seq_;
        look_.reset();
        pictures_ = {};
        pictures_.game = game, pictures_.part = part, pictures_.page = page;
        if (!available_ || game <= 0) return;
        pictures_.state = ArtState::Loading;
        look_ = pictures_;
    }
    wake_.notify_one();
}

ArtPictures SteamGridDb::Pictures() const {
    std::lock_guard lock(mutex_);
    return pictures_;
}

SteamGridDb::Answer SteamGridDb::Get(const std::string &url) {
    const auto now = Clock::now();
    if (const auto it = cache_.find(url); it != cache_.end() && now - it->second.first < kKeep) return {200, it->second.second};
    while (!recent_.empty() && now - recent_.front() > std::chrono::minutes(1)) recent_.pop_front();
    if (recent_.size() >= kPerMinute) return {429, {}}; // the key is everybody's: said at once, rather than a long wait
    recent_.push_back(now);
    Answer answer = fetch_(url);
    if (answer.status == 200) {
        if (cache_.size() >= kKept) cache_.clear();
        cache_[url] = {Clock::now(), answer.body};
    }
    return answer;
}

void SteamGridDb::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stop_ || search_ || look_; });
        if (stop_) return;
        if (search_) {
            const uint64_t seq = search_seq_;
            ArtGames found;
            found.search = *std::exchange(search_, std::nullopt);
            lock.unlock();
            const Answer answer = Get(SteamGridDbSearchUrl(found.search));
            const bool ok = answer.status == 200 && ParseSteamGridDbGames(answer.body, found);
            found.state = ok ? ArtState::Ready : ArtState::Failed;
            if (!ok) found.error = ErrorOf(answer.status);
            lock.lock();
            if (seq == search_seq_) found_ = std::move(found);
        } else {
            const uint64_t seq = look_seq_;
            ArtPictures pictures = *std::exchange(look_, std::nullopt);
            lock.unlock();
            const Answer answer = Get(SteamGridDbPicturesUrl(pictures.game, pictures.part, pictures.page));
            const bool ok = answer.status == 200 && ParseSteamGridDbPictures(answer.body, pictures);
            pictures.state = ok ? ArtState::Ready : ArtState::Failed;
            if (!ok) pictures.error = ErrorOf(answer.status);
            lock.lock();
            if (seq == look_seq_) pictures_ = std::move(pictures);
        }
    }
}

} // namespace infinity::core::games
