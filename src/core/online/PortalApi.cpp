#include "core/online/PortalApi.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

extern "C" {
#include "plat_http.h"
}

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

constexpr size_t kMaxBytes = 2 * 1024 * 1024;

int Int(yyjson_val *obj, const char *key, int fallback = 0) {
    yyjson_val *v = json::Get(obj, key);
    return yyjson_is_num(v) ? static_cast<int>(yyjson_get_num(v)) : fallback;
}

BoardRow Row(yyjson_val *v) {
    BoardRow r;
    r.rank = Int(v, "rank");
    r.name = json::Str(v, "name");
    r.avatar = json::Str(v, "avatar");
    r.vr = Int(v, "vr");
    r.races = Int(v, "races", -1);
    r.points = Int(v, "points");
    r.grade = json::Str(v, "grade");
    r.wins = Int(v, "wins");
    r.losses = Int(v, "losses");
    r.win_rate = Int(v, "winRate");
    return r;
}

std::vector<TrackRecord> TrackList(yyjson_val *arr) {
    std::vector<TrackRecord> out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(arr, i, n, v) {
        if (!yyjson_is_obj(v)) continue;
        TrackRecord t;
        t.course = static_cast<uint32_t>(json::Num(v, "course")); // unsigned: past an int
        t.name = json::Str(v, "name");
        t.msec = std::max(0, Int(v, "msec"));
        t.rank = Int(v, "rank");
        if (yyjson_val *holder = json::Get(v, "holder"); yyjson_is_obj(holder)) t.holder = json::Str(holder, "name"), t.avatar = json::Str(holder, "avatar");
        out.push_back(std::move(t));
    }
    return out;
}

// "at": Unix seconds (0: none)
int64_t At(yyjson_val *v) {
    yyjson_val *at = json::Get(v, "at");
    return yyjson_is_num(at) ? static_cast<int64_t>(yyjson_get_num(at)) : 0;
}

GameStats Stats(yyjson_val *v) {
    GameStats s;
    s.game = json::Str(v, "game");
    s.title = json::Str(v, "title");
    s.rank = Int(v, "rank");
    s.of = Int(v, "of");
    s.vr = Int(v, "vr");
    s.races = Int(v, "races", -1);
    s.page = Int(v, "page");
    s.at = At(v);
    return s;
}

// A fighting game's mastery: its numbers, overall and on each fighter (the most points first, as the server sends them).
Mastery MasteryOf(yyjson_val *v) {
    Mastery m;
    m.points = Int(v, "points"), m.games = Int(v, "games"), m.wins = Int(v, "wins"), m.place = Int(v, "place"), m.of = Int(v, "of");
    size_t i, n;
    yyjson_val *f;
    yyjson_arr_foreach(json::Get(v, "fighters"), i, n, f) {
        if (!yyjson_is_obj(f)) continue;
        FighterMastery fm;
        fm.fighter = json::Str(f, "fighter");
        fm.name = json::Str(f, "fighterName");
        fm.points = Int(f, "points"), fm.games = Int(f, "games"), fm.wins = Int(f, "wins"), fm.place = Int(f, "place"), fm.of = Int(f, "of");
        if (!fm.fighter.empty() || !fm.name.empty()) m.fighters.push_back(std::move(fm));
    }
    return m;
}

RankedMonth Month(yyjson_val *v) {
    RankedMonth m;
    m.month = json::Str(v, "month");
    m.grade = json::Str(v, "grade");
    m.points = Int(v, "points");
    m.rank = Int(v, "rank");
    m.of = Int(v, "of");
    m.wins = Int(v, "wins");
    m.losses = Int(v, "losses");
    m.quits = Int(v, "quits");
    m.progress = static_cast<float>(json::Num(v, "progress", -1));
    return m;
}

std::vector<LobbyPlayer> Players(yyjson_val *arr) {
    std::vector<LobbyPlayer> out;
    if (!yyjson_is_arr(arr)) return out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(arr, i, n, v) {
        LobbyPlayer p;
        p.name = json::Str(v, "name");
        p.avatar = json::Str(v, "avatar");
        if (p.avatar.empty()) p.avatar = json::Str(v, "avatarUrl");
        for (const PlaysOn on : {PlaysOn::Switch, PlaysOn::Ps5})
            if (Int(v, "platform") == static_cast<int>(on)) p.on = on;
        p.count = Int(v, "count", 1);
        if (!p.name.empty()) out.push_back(std::move(p));
    }
    return out;
}

int64_t Now() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string Base64UrlDecode(std::string_view in) {
    std::string out;
    int bits = 0;
    uint32_t acc = 0;
    for (const char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '-' || c == '+') v = 62;
        else if (c == '_' || c == '/') v = 63;
        else break;
        acc = (acc << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += static_cast<char>((acc >> bits) & 0xFF);
        }
    }
    return out;
}

std::string Escape(const std::string &s) {
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') out += static_cast<char>(c);
        else {
            static const char *hex = "0123456789ABCDEF";
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// A JSON string with its quotes: quotes, backslashes and control characters escaped.
std::string JsonText(const std::string &s) {
    std::string out = "\"";
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') out += '\\', out += ch;
        else if (c < 0x20) {
            static const char *hex = "0123456789abcdef";
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else out += ch;
    }
    return out + "\"";
}

constexpr int kPostTimeoutMs = 15000;

} // namespace

std::string_view ReportReasonId(ReportReason reason) {
    switch (reason) {
    case ReportReason::Cheating: return "cheating";
    case ReportReason::OffensiveName: return "offensive-name";
    case ReportReason::Harassment: return "harassment";
    case ReportReason::Other: break;
    }
    return "other";
}

std::string ReportBody(const std::string &name, ReportReason reason) {
    return "{\"name\":" + JsonText(name) + ",\"reason\":" + JsonText(std::string(ReportReasonId(reason))) + "}";
}

int64_t TokenExpiry(std::string_view token) {
    const size_t a = token.find('.');
    const size_t b = a == std::string_view::npos ? a : token.find('.', a + 1);
    if (b == std::string_view::npos) return 0;
    const std::string payload = Base64UrlDecode(token.substr(a + 1, b - a - 1));
    const json::Doc doc(payload);
    return static_cast<int64_t>(json::Num(doc.Root(), "exp"));
}

std::optional<Leaderboard> ParseLeaderboard(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root) || !yyjson_is_arr(json::Get(root, "rows"))) return std::nullopt;
    Leaderboard b;
    b.game = json::Str(root, "game");
    b.title = json::Str(root, "title");
    b.kind = json::Str(root, "kind");
    b.scope = json::Str(root, "scope");
    b.month = json::Str(root, "month");
    b.page = Int(root, "page", 1);
    b.pages = Int(root, "pages", 1);
    b.total = Int(root, "total");
    b.at = At(root);
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(json::Get(root, "rows"), i, n, v) b.rows.push_back(Row(v));
    if (yyjson_val *me = json::Get(root, "me"); yyjson_is_obj(me)) b.me = Row(me);
    if (yyjson_val *modes = json::Get(root, "modes"); yyjson_is_arr(modes)) {
        size_t mi, mn;
        yyjson_val *mv;
        yyjson_arr_foreach(modes, mi, mn, mv) {
            BoardMode mode;
            mode.scope = json::Str(mv, "scope");
            mode.name = json::Str(mv, "name");
            mode.rackets = json::Str(mv, "rackets");
            mode.doubles = yyjson_get_bool(json::Get(mv, "doubles"));
            mode.players = Int(mv, "players");
            if (!mode.scope.empty()) b.modes.push_back(std::move(mode));
        }
    }
    return b;
}

std::optional<TrackBoard> ParseTrackBoard(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    yyjson_val *tracks = yyjson_is_obj(root) ? json::Get(root, "tracks") : nullptr;
    if (!yyjson_is_arr(tracks)) return std::nullopt;
    return TrackBoard{json::Str(root, "game"), TrackList(tracks), At(root)};
}

std::optional<GameStats> ParsePlayerGame(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    // a fighting game's: its mastery (null: a player its server has never seen, an empty card); "at" in milliseconds
    if (yyjson_val *mastery = json::Get(root, "mastery"); mastery && (yyjson_is_obj(mastery) || yyjson_is_null(mastery))) {
        GameStats s;
        s.game = json::Str(root, "game");
        s.mastery = yyjson_is_obj(mastery) ? MasteryOf(mastery) : Mastery{};
        s.rank = s.mastery->place, s.of = s.mastery->of;
        s.at = At(root) / 1000;
        return s;
    }
    yyjson_val *tracks = yyjson_is_obj(root) ? json::Get(root, "tracks") : nullptr;
    if (!yyjson_is_arr(tracks)) return std::nullopt;
    yyjson_val *place = json::Get(root, "stats"); // null without one
    GameStats s = yyjson_is_obj(place) ? Stats(place) : GameStats{};
    s.game = json::Str(root, "game");
    s.tracks = TrackList(tracks);
    if (const int64_t at = At(root)) s.at = at;
    return s;
}

std::string RaceTime(int msec) {
    msec = std::max(0, msec);
    return std::format("{}:{:02}.{:03}", msec / 60000, msec / 1000 % 60, msec % 1000);
}

std::vector<TrackRecord> FastestFirst(std::vector<TrackRecord> tracks) {
    std::erase_if(tracks, [](const TrackRecord &t) { return t.msec <= 0; });
    std::stable_sort(tracks.begin(), tracks.end(), [](const TrackRecord &a, const TrackRecord &b) { return a.msec < b.msec; });
    return tracks;
}

std::optional<Lobbies> ParseLobbies(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root)) return std::nullopt;
    Lobbies l;
    l.supported = json::Bool(root, "supported");
    l.known = yyjson_is_num(json::Get(root, "at"));
    yyjson_val *players = json::Get(root, "players");
    l.online = Int(players, "online");
    l.in_lobbies = Int(players, "inLobbies");
    l.searching = Int(players, "searching");
    if (yyjson_val *arr = json::Get(root, "lobbies"); yyjson_is_arr(arr)) {
        size_t i, n;
        yyjson_val *v;
        yyjson_arr_foreach(arr, i, n, v) {
            Lobby lobby;
            lobby.state = json::Str(v, "state");
            lobby.kind_name = json::Str(v, "kindName");
            lobby.state_name = json::Str(v, "stateName");
            lobby.course = json::Str(json::Get(v, "course"), "name");
            lobby.capacity = Int(v, "capacity");
            lobby.taken = Int(v, "taken");
            lobby.more_players = Int(v, "morePlayers");
            lobby.players = Players(json::Get(v, "players"));
            l.lobbies.push_back(std::move(lobby));
        }
    }
    l.idle = Players(json::Get(root, "idle"));
    return l;
}

std::optional<Profile> ParseProfile(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root) || json::Str(root, "name").empty()) return std::nullopt;
    Profile p;
    p.name = json::Str(root, "name");
    p.avatar = json::Str(root, "avatarUrl");
    p.relation = json::Str(root, "relation");
    p.online = json::Bool(root, "online");
    if (yyjson_val *playing = json::Get(root, "playing"); yyjson_is_obj(playing)) {
        p.playing_game = json::Str(playing, "game");
        p.playing_title = json::Str(playing, "title");
        p.in_lobby = json::Bool(playing, "inLobby");
        p.playing_state = json::Str(playing, "stateName");
        if (p.playing_state.empty()) p.playing_state = json::Str(playing, "kindName");
        p.playing_course = json::Str(json::Get(playing, "course"), "name");
    }
    size_t i, n;
    yyjson_val *v;
    if (yyjson_val *stats = json::Get(root, "stats"); yyjson_is_arr(stats)) {
        yyjson_arr_foreach(stats, i, n, v) {
            GameStats s = Stats(v);
            if (!s.game.empty()) p.stats.push_back(std::move(s));
        }
    }
    if (yyjson_val *ranked = json::Get(root, "ranked"); yyjson_is_arr(ranked)) {
        yyjson_arr_foreach(ranked, i, n, v) {
            RankedGame g;
            g.game = json::Str(v, "game");
            g.title = json::Str(v, "title");
            size_t j, m;
            yyjson_val *mv;
            if (yyjson_val *modes = json::Get(v, "modes"); yyjson_is_arr(modes)) {
                yyjson_arr_foreach(modes, j, m, mv) {
                    RankedMode mode;
                    mode.mode = json::Str(mv, "mode");
                    mode.name = json::Str(mv, "name");
                    mode.rackets = json::Str(mv, "rackets");
                    mode.doubles = json::Bool(mv, "doubles");
                    if (yyjson_val *current = json::Get(mv, "current"); yyjson_is_obj(current)) mode.current = Month(current);
                    if (yyjson_val *history = json::Get(mv, "history"); yyjson_is_arr(history)) {
                        size_t k, o;
                        yyjson_val *hv;
                        yyjson_arr_foreach(history, k, o, hv) if (yyjson_is_obj(hv)) mode.history.push_back(Month(hv));
                    }
                    g.modes.push_back(std::move(mode));
                }
            }
            if (!g.game.empty() || !g.title.empty()) p.ranked.push_back(std::move(g));
        }
    }
    if (yyjson_val *friends = json::Get(root, "friends"); yyjson_is_arr(friends)) {
        p.friends_visible = true;
        yyjson_arr_foreach(friends, i, n, v) {
            ProfileFriend f;
            f.name = json::Str(v, "name");
            f.avatar = json::Str(v, "avatarUrl");
            f.state = json::Str(v, "state");
            f.game = json::Str(v, "game");
            f.game_name = json::Str(v, "gameName");
            if (!f.name.empty()) p.friends.push_back(std::move(f));
        }
    }
    return p;
}

std::optional<AlertList> ParseAlerts(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root(), *seq = json::Get(root, "seq");
    if (!yyjson_is_obj(root) || !yyjson_is_num(seq)) return std::nullopt;
    AlertList out;
    out.seq = static_cast<int64_t>(yyjson_get_num(seq)); // milliseconds: past an int
    out.every = Int(root, "every", out.every);
    size_t i, n;
    yyjson_val *v;
    if (yyjson_val *follows = json::Get(root, "follows"); yyjson_is_arr(follows))
        yyjson_arr_foreach(follows, i, n, v) if (const std::string game = json::Str(v); !game.empty()) out.follows.push_back(game);
    if (yyjson_val *alerts = json::Get(root, "alerts"); yyjson_is_arr(alerts))
        yyjson_arr_foreach(alerts, i, n, v) {
            LobbyAlert a;
            a.game = json::Str(v, "game");
            if (json::Str(v, "kind") != "lobby" || a.game.empty()) continue;
            a.seq = static_cast<int64_t>(json::Num(v, "seq")), a.at = static_cast<int64_t>(json::Num(v, "at"));
            a.players = std::max(0, Int(v, "players"));
            out.alerts.push_back(std::move(a));
        }
    return out;
}

PortalResult<AlertList> PortalApi::Alerts(std::optional<int64_t> after) {
    auto r = Get("/api/v1/alerts" + (after ? "?after=" + std::to_string(*after) : std::string()));
    PortalResult<AlertList> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParseAlerts(*r.value);
    return out;
}

std::string PortalApi::Token(bool fresh) {
    std::lock_guard lock(mutex_);
    if (!fresh && !token_.empty() && Now() < expires_ - 60) return token_;
    auto r = tokens_.IdentityToken(origin_);
    if (!r.status.Ok()) {
        token_.clear();
        if (r.status.code != kNotSignedIn) log::Info("portal: no token ({} {})", r.status.status, r.status.code);
        return "";
    }
    token_ = r.value;
    expires_ = TokenExpiry(token_);
    if (expires_ == 0) expires_ = Now() + 300;
    return token_;
}

PortalResult<std::string> PortalApi::Get(const std::string &path) {
    PortalResult<std::string> out;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const std::string token = Token(attempt > 0);
        if (token.empty()) {
            out.error = kNotSignedIn;
            return out;
        }
        std::string body;
        int status = 0;
        system::HttpStreamHandlers h;
        h.headers = {"Authorization: Bearer " + token, "Accept: application/json"};
        h.on_response = [&](int s, uint64_t length) {
            status = s;
            return length <= kMaxBytes;
        };
        h.on_data = [&](const char *data, size_t size) {
            if (body.size() + size > kMaxBytes) return false;
            body.append(data, size);
            return true;
        };
        system::HttpGetStream(origin_ + path, 0, h);
        out.status = status;
        if (status == 401 && attempt == 0) continue; // the token ended early: a new one, once
        if (status == 200) out.value = std::move(body);
        else {
            const json::Doc doc(body);
            out.error = json::Str(doc.Root(), "error");
        }
        return out;
    }
    return out;
}

PortalResult<std::string> PortalApi::Post(const std::string &path, const std::string &payload) {
    PortalResult<std::string> out;
    const std::string url = origin_ + path;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const std::string token = Token(attempt > 0);
        if (token.empty()) {
            out.error = kNotSignedIn;
            return out;
        }
        std::string body(16 * 1024, '\0');
        PlatHttpRequest q{};
        q.method = "POST";
        q.url = url.c_str();
        q.bearer = token.c_str();
        q.body = payload.c_str();
        q.body_len = payload.size();
        q.accept = "application/json";
        q.timeout_ms = kPostTimeoutMs;
        q.no_redirect = 1; // the token goes to the portal only
        const PlatHttpResult r = plat_http_ex(&q, body.data(), body.size());
        body.resize(r.length);
        out.status = r.status;
        if (r.status == 401 && attempt == 0) continue; // the token ended early: a new one, once
        if (r.status >= 200 && r.status < 300) out.value = std::move(body);
        else if (r.status != 0) {
            const json::Doc doc(body);
            out.error = json::Str(doc.Root(), "error");
        }
        return out;
    }
    return out;
}

PortalResult<bool> PortalApi::ReportPlayer(const std::string &name, ReportReason reason) {
    auto r = Post("/api/v1/reports", ReportBody(name, reason));
    PortalResult<bool> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = true;
    else log::Info("portal: a report was not taken ({} {})", r.status, r.error);
    return out;
}

PortalResult<Leaderboard> PortalApi::Board(const std::string &game, const std::string &scope, int page) {
    auto r = Get("/api/v1/games/" + Escape(game) + "/leaderboard?" + (scope.empty() ? "" : "scope=" + Escape(scope) + "&") + "page=" + std::to_string(page));
    PortalResult<Leaderboard> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParseLeaderboard(*r.value);
    return out;
}

PortalResult<TrackBoard> PortalApi::Tracks(const std::string &game) {
    auto r = Get("/api/v1/games/" + Escape(game) + "/leaderboard?board=tracks");
    PortalResult<TrackBoard> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParseTrackBoard(*r.value);
    return out;
}

PortalResult<Lobbies> PortalApi::LiveLobbies(const std::string &game) {
    auto r = Get("/api/v1/games/" + Escape(game) + "/lobbies");
    PortalResult<Lobbies> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParseLobbies(*r.value);
    return out;
}

PortalResult<Profile> PortalApi::PlayerProfile(const std::string &name) {
    auto r = Get(name.empty() ? std::string("/api/v1/me") : "/api/v1/profile/" + Escape(name));
    PortalResult<Profile> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParseProfile(*r.value);
    return out;
}

PortalResult<GameStats> PortalApi::PlayerGame(const std::string &game, const std::string &name) {
    auto r = Get("/api/v1/games/" + Escape(game) + "/players/" + Escape(name));
    PortalResult<GameStats> out{r.status, r.error, std::nullopt};
    if (r.value) out.value = ParsePlayerGame(*r.value);
    return out;
}

} // namespace infinity::core::online