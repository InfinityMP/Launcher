#include "core/mods/GameBanana.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include <yyjson.h>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

namespace infinity::core::mods {

namespace json = games::json;
namespace log = core::log;
using Clock = std::chrono::steady_clock;

namespace {

constexpr const char *kApi = "https://gamebanana.com/apiv11/";
constexpr auto kKeep = std::chrono::minutes(10);
constexpr size_t kPerMinute = 60;
constexpr size_t kMaxAnswer = 8 * 1024 * 1024;
constexpr size_t kShots = 6;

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
    if (yyjson_is_int(v)) return static_cast<int>(yyjson_get_sint(v));
    if (yyjson_is_str(v)) return std::atoi(yyjson_get_str(v));
    return 0;
}

std::string Name(yyjson_val *obj, const char *key) { return json::Str(json::Get(obj, key), "_sName"); }

// A preview image's address: its base and the file of the size wanted, else its own.
std::string ImageUrl(yyjson_val *image, const char *size_key) {
    const std::string base = json::Str(image, "_sBaseUrl");
    std::string file = json::Str(image, size_key);
    if (file.empty()) file = json::Str(image, "_sFile");
    if (base.empty() || file.empty()) return {};
    return base + "/" + file;
}

bool Mature(yyjson_val *record) {
    if (json::Bool(record, "_bHasContentRatings")) return true;
    yyjson_val *ratings = json::Get(record, "_aContentRatings");
    if ((yyjson_is_obj(ratings) && yyjson_obj_size(ratings) > 0) || (yyjson_is_arr(ratings) && yyjson_arr_size(ratings) > 0)) return true;
    return json::Str(record, "_sInitialVisibility") == "hide";
}

// "&amp;" and the others, "&#39;", "&#x27;"; one it does not know stays as written.
std::string Unescape(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        const size_t end = s.find(';', i);
        if (end == std::string_view::npos || end - i > 10) {
            out += s[i];
            continue;
        }
        const std::string_view name = s.substr(i + 1, end - i - 1);
        uint32_t code = 0;
        if (name == "amp") code = '&';
        else if (name == "lt") code = '<';
        else if (name == "gt") code = '>';
        else if (name == "quot") code = '"';
        else if (name == "apos") code = '\'';
        else if (name == "nbsp") code = ' ';
        else if (name.size() > 1 && name[0] == '#') code = static_cast<uint32_t>(std::strtoul(std::string(name.substr(name[1] == 'x' ? 2 : 1)).c_str(), nullptr, name[1] == 'x' ? 16 : 10));
        if (!code) {
            out += s[i];
            continue;
        }
        // as UTF-8
        if (code < 0x80) out += static_cast<char>(code);
        else if (code < 0x800) out += static_cast<char>(0xC0 | (code >> 6)), out += static_cast<char>(0x80 | (code & 0x3F));
        else if (code < 0x10000)
            out += static_cast<char>(0xE0 | (code >> 12)), out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
        else
            out += static_cast<char>(0xF0 | (code >> 18)), out += static_cast<char>(0x80 | ((code >> 12) & 0x3F)),
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
        i = end;
    }
    return out;
}

std::string LowerAscii(std::string_view s) {
    std::string out(s);
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

std::string GameBananaListUrl(const ModQuery &q, int per_page) {
    const std::string page = "_nPage=" + std::to_string(std::max(q.page, 1)) + "&_nPerpage=" + std::to_string(per_page);
    if (!q.search.empty())
        return std::string(kApi) + "Util/Search/Results?_sModelName=Mod&_sSearchString=" + Encode(q.search) + "&_idGameRow=" + std::to_string(q.game) + "&" + page;
    const char *sort = q.sort == ModSort::Newest ? "Generic_Newest" : q.sort == ModSort::Liked ? "Generic_MostLiked" : "Generic_MostDownloaded";
    return std::string(kApi) + "Mod/Index?_aFilters%5BGeneric_Game%5D=" + std::to_string(q.game) + "&_sSort=" + sort + "&" + page;
}

std::string GameBananaProfileUrl(int mod) { return std::string(kApi) + "Mod/" + std::to_string(mod) + "/ProfilePage"; }

std::string GameBananaGameUrl(int game) { return "https://gamebanana.com/games/" + std::to_string(game); }

bool IsGameBananaUrl(std::string_view url) {
    if (!url.starts_with("https://")) return false;
    std::string_view host = url.substr(8);
    host = host.substr(0, host.find_first_of("/?#"));
    if (host.find_first_of("@:") != std::string_view::npos) return false; // no user, no port: the host as it reads
    const std::string h = LowerAscii(host);
    return h == "gamebanana.com" || (h.size() > 15 && h.ends_with(".gamebanana.com"));
}

std::string PlainText(std::string_view html, size_t most) {
    std::string text;
    for (size_t i = 0; i < html.size();) {
        if (html[i] != '<') {
            text += html[i++];
            continue;
        }
        const size_t end = html.find('>', i);
        if (end == std::string_view::npos) break;
        std::string tag = LowerAscii(html.substr(i + 1, end - i - 1));
        const bool closing = !tag.empty() && tag.front() == '/';
        if (closing) tag.erase(0, 1);
        tag = tag.substr(0, tag.find_first_of(" \t\n/"));
        if (!closing && tag == "li") text += "\n• ";
        else if (tag == "br" || (closing && (tag == "p" || tag == "li" || tag == "ul" || tag == "ol" || tag == "div" ||
                                             (tag.size() == 2 && tag[0] == 'h' && std::isdigit(static_cast<unsigned char>(tag[1]))))))
            text += "\n";
        i = end + 1;
    }
    text = Unescape(text);
    // spaces and tabs as one, blank lines dropped, each line trimmed
    std::string out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) nl = text.size();
        std::string line;
        for (size_t k = start; k < nl; ++k) {
            const char c = text[k] == '\t' || text[k] == '\r' ? ' ' : text[k];
            if (c == ' ' && (line.empty() || line.back() == ' ')) continue;
            line += c;
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        if (!line.empty()) out += (out.empty() ? "" : "\n") + line;
        start = nl + 1;
    }
    if (most && out.size() > most) {
        size_t cut = most;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut; // not inside a character
        out.resize(cut);
        while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
        out += "…";
    }
    return out;
}

std::string LicenseText(std::string_view html) {
    const std::string lower = LowerAscii(html);
    const std::string_view mark = "creativecommons.org/licenses/";
    if (const size_t at = lower.find(mark); at != std::string::npos) {
        size_t i = at + mark.size();
        std::string kind, version;
        while (i < lower.size() && (std::isalpha(static_cast<unsigned char>(lower[i])) || lower[i] == '-')) kind += lower[i++];
        if (i < lower.size() && lower[i] == '/') ++i;
        while (i < lower.size() && (std::isdigit(static_cast<unsigned char>(lower[i])) || lower[i] == '.')) version += lower[i++];
        if (!kind.empty() && !version.empty()) {
            for (char &c : kind) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return "CC " + kind + " " + version;
        }
    }
    const std::string plain = PlainText(html, 300);
    return plain.empty() ? "-" : plain;
}

bool ParseGameBananaList(std::string_view text, ModList &out) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    yyjson_val *records = json::Get(root, "_aRecords");
    if (!yyjson_is_arr(records)) return false;
    yyjson_val *meta = json::Get(root, "_aMetadata");
    out.total = Int(meta, "_nRecordCount");
    if (const int per = Int(meta, "_nPerpage"); per > 0) out.per_page = per;
    out.cards.clear();
    size_t i, n;
    yyjson_val *r;
    yyjson_arr_foreach(records, i, n, r) {
        if (const std::string model = json::Str(r, "_sModelName"); !model.empty() && model != "Mod") continue;
        ModCard c;
        c.id = Int(r, "_idRow");
        if (c.id <= 0) continue;
        c.name = Unescape(json::Str(r, "_sName"));
        c.author = Name(r, "_aSubmitter");
        c.category = Name(r, "_aRootCategory");
        c.url = json::Str(r, "_sProfileUrl");
        if (!IsGameBananaUrl(c.url)) c.url = "https://gamebanana.com/mods/" + std::to_string(c.id);
        c.likes = Int(r, "_nLikeCount");
        c.views = Int(r, "_nViewCount");
        c.mature = Mature(r);
        if (yyjson_val *images = json::Get(json::Get(r, "_aPreviewMedia"), "_aImages"); yyjson_arr_size(images) > 0)
            c.thumb = ImageUrl(yyjson_arr_get_first(images), "_sFile220");
        if (!IsGameBananaUrl(c.thumb)) c.thumb.clear();
        out.cards.push_back(std::move(c));
    }
    return true;
}

bool ParseGameBananaProfile(std::string_view text, int game, ModDetail &out, std::string *error) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root) || Int(root, "_idRow") <= 0) {
        if (error) *error = "not-found";
        return false;
    }
    if (game && Int(json::Get(root, "_aGame"), "_idRow") != game) {
        if (error) *error = "other-game";
        return false;
    }
    out.id = Int(root, "_idRow");
    out.name = Unescape(json::Str(root, "_sName"));
    out.author = Name(root, "_aSubmitter");
    out.version = json::Str(root, "_sVersion");
    out.license = LicenseText(json::Str(root, "_sLicense"));
    out.category = Name(root, "_aCategory");
    if (out.category.empty()) out.category = Name(root, "_aRootCategory");
    out.url = json::Str(root, "_sProfileUrl");
    if (!IsGameBananaUrl(out.url)) out.url = "https://gamebanana.com/mods/" + std::to_string(out.id);
    out.text = PlainText(json::Str(root, "_sText"), 4000);
    out.likes = Int(root, "_nLikeCount");
    out.downloads = Int(root, "_nDownloadCount");
    out.views = Int(root, "_nViewCount");
    out.mature = Mature(root);
    out.shots.clear();
    out.files.clear();
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(json::Get(json::Get(root, "_aPreviewMedia"), "_aImages"), i, n, v) {
        if (out.shots.size() >= kShots) break;
        if (std::string url = ImageUrl(v, "_sFile530"); IsGameBananaUrl(url)) out.shots.push_back(std::move(url));
    }
    yyjson_arr_foreach(json::Get(root, "_aFiles"), i, n, v) {
        ModFile f;
        f.id = Int(v, "_idRow");
        f.name = json::Str(v, "_sFile");
        f.size = json::U64(v, "_nFilesize");
        f.md5 = LowerAscii(json::Str(v, "_sMd5Checksum"));
        f.url = json::Str(v, "_sDownloadUrl");
        if (f.url.empty() && f.id > 0) f.url = "https://gamebanana.com/dl/" + std::to_string(f.id);
        f.clean = json::Str(v, "_sAvResult") == "clean";
        f.description = PlainText(json::Str(v, "_sDescription"), 200);
        f.downloads = Int(v, "_nDownloadCount");
        if (f.id > 0 && !f.name.empty() && IsGameBananaUrl(f.url)) out.files.push_back(std::move(f));
    }
    return true;
}

namespace {

std::optional<std::string> HttpFetch(const std::string &url) {
    std::string body;
    int status = 0;
    system::HttpStreamHandlers h;
    h.headers = {"Accept: application/json"};
    h.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= kMaxAnswer;
    };
    h.on_data = [&](const char *data, size_t size) {
        if (body.size() + size > kMaxAnswer) return false;
        body.append(data, size);
        return true;
    };
    const auto r = system::HttpGetStream(url, 0, h);
    if (status != 200 || r.aborted || body.empty()) {
        log::Warning("gamebanana: {} not read ({} {})", url, status, r.error);
        return std::nullopt;
    }
    return body;
}

} // namespace

GameBananaSource::GameBananaSource(Fetch fetch) : fetch_(fetch ? std::move(fetch) : Fetch(HttpFetch)), worker_([this] { Work(); }) {}

GameBananaSource::~GameBananaSource() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void GameBananaSource::List(const ModQuery &query) {
    {
        std::lock_guard lock(mutex_);
        listing_ = ModList();
        listing_.state = ModList::State::Loading;
        listing_.query = query;
        Ask ask;
        ask.list = true;
        ask.query = query;
        ask.seq = ++list_seq_;
        // an older list still waiting is not the one shown any more
        asks_.erase(std::remove_if(asks_.begin(), asks_.end(), [](const Ask &a) { return a.list; }), asks_.end());
        asks_.push_back(ask);
    }
    wake_.notify_one();
}

ModList GameBananaSource::Listing() const {
    std::lock_guard lock(mutex_);
    return listing_;
}

void GameBananaSource::Open(int game, int mod) {
    {
        std::lock_guard lock(mutex_);
        ModDetail &d = details_[mod];
        if (d.state == ModDetail::State::Ready || d.state == ModDetail::State::Loading) return; // known, or on its way
        d = ModDetail();
        d.id = mod;
        d.state = ModDetail::State::Loading;
        Ask ask;
        ask.list = false;
        ask.game = game, ask.mod = mod;
        asks_.push_front(ask); // a page the player opened comes before a list
        if (details_.size() > 48) // the oldest ones go (not the one asked for)
            for (auto it = details_.begin(); it != details_.end() && details_.size() > 48;)
                it = it->first != mod && it->second.state != ModDetail::State::Loading ? details_.erase(it) : std::next(it);
    }
    wake_.notify_one();
}

ModDetail GameBananaSource::Detail(int mod) const {
    std::lock_guard lock(mutex_);
    const auto it = details_.find(mod);
    return it == details_.end() ? ModDetail() : it->second;
}

std::optional<std::string> GameBananaSource::Get(const std::string &url) {
    const auto now = Clock::now();
    if (const auto it = cache_.find(url); it != cache_.end() && now - it->second.first < kKeep) return it->second.second;
    while (!recent_.empty() && now - recent_.front() > std::chrono::minutes(1)) recent_.pop_front();
    if (recent_.size() >= kPerMinute) { // GameBanana's limit kept: wait for the oldest ask to be a minute old
        std::unique_lock lock(mutex_);
        wake_.wait_until(lock, recent_.front() + std::chrono::minutes(1), [this] { return stop_; });
        if (stop_) return std::nullopt;
    }
    recent_.push_back(Clock::now());
    auto body = fetch_(url);
    if (body) {
        if (cache_.size() > 64) cache_.clear();
        cache_[url] = {Clock::now(), *body};
    }
    return body;
}

void GameBananaSource::Work() {
    for (;;) {
        Ask ask;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !asks_.empty(); });
            if (stop_) return;
            ask = asks_.front();
            asks_.pop_front();
            if (ask.list && ask.seq != list_seq_) continue;
        }
        if (ask.list) {
            ModList list;
            list.query = ask.query;
            const auto body = Get(GameBananaListUrl(ask.query, list.per_page));
            const bool ok = body && ParseGameBananaList(*body, list);
            list.state = ok ? ModList::State::Ready : ModList::State::Failed;
            if (!ok) list.error = "net";
            std::lock_guard lock(mutex_);
            if (ask.seq == list_seq_) listing_ = std::move(list);
        } else {
            ModDetail detail;
            std::string error;
            const auto body = Get(GameBananaProfileUrl(ask.mod));
            const bool ok = body && ParseGameBananaProfile(*body, ask.game, detail, &error);
            detail.id = ask.mod;
            detail.state = ok ? ModDetail::State::Ready : ModDetail::State::Failed;
            if (!ok) detail.error = body ? error : "net";
            std::lock_guard lock(mutex_);
            details_[ask.mod] = std::move(detail);
        }
    }
}

} // namespace infinity::core::mods
