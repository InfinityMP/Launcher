#include "core/online/RoomCommunity.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

constexpr auto kRoomsEvery = std::chrono::seconds(15);
constexpr auto kBoardEvery = std::chrono::minutes(5);
constexpr auto kAgain = std::chrono::seconds(15);       // after a failure
constexpr auto kAskedLately = std::chrono::seconds(30); // a page that stopped asking: left to rest
constexpr size_t kMaxRooms = 64, kMaxName = 48;

int Count(yyjson_val *obj, const char *key) { return static_cast<int>(std::clamp(json::Num(obj, key, 0), 0.0, 1e9)); }

// A stranger's text: no control characters, cut at a whole UTF-8 character.
std::string Clean(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return c < 0x20 || c == 0x7F; }), s.end());
    if (s.size() > kMaxName) {
        size_t n = kMaxName;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
        s.resize(n);
    }
    const size_t from = s.find_first_not_of(' '), to = s.find_last_not_of(' ');
    return from == std::string::npos ? "" : s.substr(from, to - from + 1);
}

std::string Escape(const std::string &s) {
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
            continue;
        }
        char hex[4];
        std::snprintf(hex, sizeof hex, "%%%02X", c);
        out += hex;
    }
    return out;
}

// "2026-12", in UTC as the records server counts its months.
std::string ThisMonth() {
    const std::chrono::year_month_day d{std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
    char text[16];
    std::snprintf(text, sizeof text, "%04d-%02u", static_cast<int>(d.year()), static_cast<unsigned>(d.month()));
    return text;
}

} // namespace

bool RoomCode(std::string_view code) {
    return !code.empty() && code.size() <= 32 && code.front() != '-' &&
           std::all_of(code.begin(), code.end(), [](unsigned char c) { return (c < 0x80 && std::isalnum(c)) || c == '-'; });
}

std::optional<Lobbies> ParseRooms(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *items = json::Get(doc.Root(), "items");
    if (!yyjson_is_arr(items)) return std::nullopt;
    Lobbies out;
    out.supported = out.known = out.rooms = true;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(items, i, n, v) {
        yyjson_val *meta = json::Get(v, "meta");
        Lobby room;
        room.code = json::Str(meta, "code");
        if (!RoomCode(room.code)) continue;
        room.kind_name = Clean(json::Str(v, "name"));
        room.version = Clean(json::Str(v, "version"));
        room.state = json::Bool(meta, "racing") ? "racing" : "waiting";
        room.capacity = Count(v, "capacity");
        room.taken = std::min(Count(v, "players"), room.capacity);
        out.in_lobbies += room.taken;
        out.lobbies.push_back(std::move(room));
        if (out.lobbies.size() == kMaxRooms) break;
    }
    out.online = out.in_lobbies;
    // a room with a seat first, the fullest of them at the top
    std::stable_sort(out.lobbies.begin(), out.lobbies.end(), [](const Lobby &a, const Lobby &b) {
        const bool seat_a = a.taken < a.capacity, seat_b = b.taken < b.capacity;
        return seat_a != seat_b ? seat_a : a.taken > b.taken;
    });
    return out;
}

std::optional<Leaderboard> ParseMonthBoard(std::string_view text, const std::string &game, const std::string &month) {
    const json::Doc doc(text);
    yyjson_val *lines = json::Get(doc.Root(), "lines");
    if (!yyjson_is_arr(lines)) return std::nullopt;
    Leaderboard b;
    b.game = game, b.kind = "points", b.month = month;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(lines, i, n, v) {
        BoardRow r;
        r.rank = Count(v, "place");
        r.name = Clean(json::Str(v, "name"));
        r.points = Count(v, "value");
        if (r.rank > 0 && !r.name.empty()) b.rows.push_back(std::move(r));
    }
    b.total = static_cast<int>(b.rows.size());
    return b;
}

std::optional<BoardRow> ParseMonthPlace(std::string_view text) {
    const json::Doc doc(text);
    BoardRow r;
    r.name = Clean(json::Str(doc.Root(), "name"));
    r.rank = Count(doc.Root(), "month_place");
    r.points = Count(doc.Root(), "month_points");
    if (r.name.empty() || r.rank == 0) return std::nullopt;
    return r;
}

RoomCommunity::RoomCommunity(Sources sources, Get get) : sources_(std::move(sources)), get_(std::move(get)) {
    worker_ = std::thread([this] { Work(); });
}

RoomCommunity::~RoomCommunity() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

CommunitySnapshot RoomCommunity::Snapshot(const std::string &game, const std::string &) {
    std::lock_guard lock(mutex_);
    const auto [it, added] = games_.try_emplace(game);
    it->second.asked = Clock::now();
    if (added) news_ = true, wake_.notify_all();
    return it->second.snap;
}

void RoomCommunity::Done(const std::string &game, const std::function<void(Entry &)> &change) {
    std::lock_guard lock(mutex_);
    Entry &e = games_[game];
    change(e);
    ++e.snap.revision;
}

void RoomCommunity::FetchRooms(const std::string &game) {
    const std::string url = sources_.beholder() + "/v2/" + game + "/listings";
    const Answer a = get_(url);
    auto rooms = a.status == 200 ? ParseRooms(a.body) : std::nullopt;
    if (!rooms) log::Info("rooms: {} answered {}", url, a.status);
    Done(game, [&](Entry &e) {
        e.rooms_due = Clock::now() + kRoomsEvery;
        e.snap.loading = false;
        e.snap.error = rooms ? "" : "offline";
        // an old list would offer rooms that are gone
        e.snap.lobbies = std::move(rooms);
    });
}

void RoomCommunity::FetchBoard(const std::string &game) {
    const auto it = sources_.records.find(game);
    if (it == sources_.records.end() || it->second.empty()) {
        Done(game, [](Entry &e) { e.board_due = Clock::now() + kBoardEvery; });
        return;
    }
    const Answer a = get_(it->second + "/v1/boards/month?limit=50");
    auto board = a.status == 200 ? ParseMonthBoard(a.body, game, ThisMonth()) : std::nullopt;
    if (board) {
        if (const std::string me = sources_.player(); !me.empty())
            if (const Answer own = get_(it->second + "/v1/players/" + Escape(me)); own.status == 200) board->me = ParseMonthPlace(own.body);
    } else {
        log::Info("records: {} answered {}", it->second, a.status);
    }
    Done(game, [&](Entry &e) {
        e.board_due = Clock::now() + (board ? std::chrono::duration_cast<Clock::duration>(kBoardEvery) : kAgain);
        if (board) e.snap.board = std::move(board); // else the last one stays
    });
}

void RoomCommunity::Work() {
    for (;;) {
        std::vector<std::string> rooms, boards;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_ || news_; });
            if (stop_) return;
            news_ = false;
            const auto now = Clock::now();
            for (const auto &[game, e] : games_) {
                if (now - e.asked > kAskedLately) continue;
                if (now >= e.rooms_due) rooms.push_back(game);
                if (now >= e.board_due) boards.push_back(game);
            }
        }
        for (const std::string &game : boards) FetchBoard(game);
        for (const std::string &game : rooms) FetchRooms(game);
    }
}

RoomCommunity::Answer HttpAnswer(const std::string &url) {
    constexpr size_t kMaxBytes = 1024 * 1024;
    RoomCommunity::Answer out;
    system::HttpStreamHandlers h;
    h.on_response = [&](int s, uint64_t length) {
        out.status = s;
        return s == 200 && length <= kMaxBytes;
    };
    h.on_data = [&](const char *data, size_t size) {
        if (out.body.size() + size > kMaxBytes) return false;
        out.body.append(data, size);
        return true;
    };
    if (system::HttpGetStream(url, 0, h).aborted && out.status == 200) out.status = 0; // cut short: no answer
    return out;
}

} // namespace infinity::core::online
