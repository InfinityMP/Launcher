#include "core/online/GameRecords.h"

#include <algorithm>
#include <cmath>
#include <future>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/online/Untrusted.h"

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

constexpr auto kEvery = std::chrono::minutes(5);        // while a page shows them
constexpr auto kGood = std::chrono::minutes(1);         // an answer's age at which a page that opens asks again
constexpr auto kAgain = std::chrono::seconds(15);       // after a failure
constexpr auto kNone = std::chrono::minutes(10);        // a server that has none: it may be a newer one by then
constexpr auto kAskedLately = std::chrono::seconds(30); // a page that stopped asking: left to rest

constexpr size_t kMaxBoards = 500, kMaxColumns = 5, kMaxLines = 100, kMaxPlaces = 500, kMaxFacts = 64;
constexpr size_t kMaxId = 32, kMaxTitle = 96, kMaxNote = 64, kMaxText = 96; // bytes
constexpr int64_t kMost = int64_t{1} << 53;                                 // a whole number JSON can carry
constexpr std::string_view kPeriods[] = {"ever", "month", "week"};

bool KnownPeriod(std::string_view p) { return std::find(std::begin(kPeriods), std::end(kPeriods), p) != std::end(kPeriods); }

bool BoardId(std::string_view id) {
    return !id.empty() && id.size() <= kMaxId &&
           std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

int64_t Whole(yyjson_val *v) {
    if (!yyjson_is_num(v)) return 0;
    const double n = yyjson_get_num(v);
    return std::isfinite(n) ? static_cast<int64_t>(std::clamp(n, -static_cast<double>(kMost), static_cast<double>(kMost))) : 0;
}

int Count(yyjson_val *obj, const char *key) { return static_cast<int>(std::clamp<int64_t>(Whole(json::Get(obj, key)), 0, 1'000'000'000)); }

// The numbers beside a line's value, as many as the board has columns for.
std::vector<int64_t> Also(yyjson_val *obj, const OwnBoard &board) {
    std::vector<int64_t> out;
    yyjson_val *also = json::Get(obj, "also");
    if (!yyjson_is_arr(also)) return out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(also, i, n, v) {
        if (out.size() + 1 >= board.columns.size()) break;
        out.push_back(Whole(v));
    }
    return out;
}

std::string Bare(std::string address) {
    while (address.ends_with('/')) address.pop_back();
    return address;
}

} // namespace

std::optional<std::vector<OwnBoard>> ParseOwnBoards(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *boards = json::Get(doc.Root(), "boards");
    if (!yyjson_is_arr(boards)) return std::nullopt;
    std::vector<OwnBoard> out;
    size_t i, n, j, m;
    yyjson_val *v, *item;
    yyjson_arr_foreach(boards, i, n, v) {
        OwnBoard b;
        b.id = json::Str(v, "id");
        if (!BoardId(b.id) || std::any_of(out.begin(), out.end(), [&](const OwnBoard &o) { return o.id == b.id; })) continue;
        b.title = CleanText(json::Str(v, "title"), kMaxTitle);
        if (b.title.empty()) b.title = b.id;
        b.group = CleanText(json::Str(v, "group"), kMaxTitle);
        b.checked = json::Bool(v, "checked", true);
        if (yyjson_val *columns = json::Get(v, "columns"); yyjson_is_arr(columns))
            yyjson_arr_foreach(columns, j, m, item) {
                if (b.columns.size() == kMaxColumns) break;
                b.columns.push_back({CleanText(json::Str(item, "title"), kMaxTitle), json::Str(item, "unit") == "ms"});
            }
        if (b.columns.empty()) b.columns.emplace_back();
        for (const std::string &p : json::Strings(v, "periods"))
            if (KnownPeriod(p) && std::find(b.periods.begin(), b.periods.end(), p) == b.periods.end()) b.periods.push_back(p);
        if (b.periods.empty()) continue; // kept for something this launcher has no words for
        out.push_back(std::move(b));
        if (out.size() == kMaxBoards) break;
    }
    return out;
}

std::optional<BoardLines> ParseOwnLines(std::string_view text, const OwnBoard &board) {
    const json::Doc doc(text);
    yyjson_val *lines = json::Get(doc.Root(), "lines");
    if (!yyjson_is_arr(lines)) return std::nullopt;
    BoardLines out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(lines, i, n, v) {
        BoardRow r;
        r.rank = Count(v, "place");
        if (r.rank == 0) continue;
        r.name = CleanText(json::Str(v, "name"), kMaxText);
        r.value = Whole(json::Get(v, "value"));
        r.also = Also(v, board);
        r.note = CleanText(json::Str(v, "note"), kMaxNote);
        out.rows.push_back(std::move(r));
        if (out.rows.size() == kMaxLines) break;
    }
    out.total = std::max(Count(doc.Root(), "total"), static_cast<int>(out.rows.size()));
    return out;
}

std::optional<Career> ParseCareer(std::string_view text, const std::vector<OwnBoard> &boards) {
    const json::Doc doc(text);
    Career out;
    out.name = CleanText(json::Str(doc.Root(), "name"), kMaxText);
    if (out.name.empty()) return std::nullopt;
    size_t i, n;
    yyjson_val *v;
    if (yyjson_val *places = json::Get(doc.Root(), "places"); yyjson_is_arr(places))
        yyjson_arr_foreach(places, i, n, v) {
            const std::string id = json::Str(v, "board");
            const auto board = std::find_if(boards.begin(), boards.end(), [&](const OwnBoard &b) { return b.id == id; });
            CareerPlace p;
            p.period = json::Str(v, "period"), p.place = Count(v, "place");
            if (board == boards.end() || p.place == 0 || !KnownPeriod(p.period)) continue;
            p.board = id, p.title = board->title, p.group = board->group, p.columns = board->columns;
            p.of = std::max(Count(v, "of"), p.place);
            p.value = Whole(json::Get(v, "value")), p.also = Also(v, *board);
            out.places.push_back(std::move(p));
            if (out.places.size() == kMaxPlaces) break;
        }
    if (yyjson_val *facts = json::Get(doc.Root(), "facts"); yyjson_is_arr(facts))
        yyjson_arr_foreach(facts, i, n, v) {
            CareerFact f;
            f.title = CleanText(json::Str(v, "title"), kMaxTitle), f.group = CleanText(json::Str(v, "group"), kMaxTitle);
            f.text = CleanText(json::Str(v, "text"), kMaxText);
            f.value = Whole(json::Get(v, "value")), f.time = json::Str(v, "unit") == "ms";
            if (f.title.empty() || (f.text.empty() && !yyjson_is_num(json::Get(v, "value")))) continue;
            out.facts.push_back(std::move(f));
            if (out.facts.size() == kMaxFacts) break;
        }
    return out;
}

OwnScope ScopeOf(const std::vector<OwnBoard> &boards, std::string_view scope) {
    const size_t slash = scope.find('/');
    const std::string_view id = scope.substr(0, slash), period = slash == std::string_view::npos ? "" : scope.substr(slash + 1);
    const auto it = std::find_if(boards.begin(), boards.end(), [&](const OwnBoard &b) { return b.id == id; });
    OwnScope out;
    out.board = it == boards.end() ? 0 : static_cast<size_t>(it - boards.begin());
    const OwnBoard &b = boards[out.board];
    out.period = std::find(b.periods.begin(), b.periods.end(), period) == b.periods.end() ? b.periods.front() : std::string(period);
    out.scope = b.id + "/" + out.period;
    return out;
}

std::string RecordsAddress(const games::InfinityProfile &game, games::IOnlineChoice &online) {
    if (game.rooms && !game.rooms->records.empty()) return Bare(game.rooms->records);
    return Bare(online.For(game).server);
}

std::string CareerAddress(const games::InfinityProfile &game, const IServerChoice &choice, IServerDirectory &servers) {
    if (game.rooms && !game.rooms->records.empty()) return Bare(game.rooms->records);
    if (game.server_game.empty()) return "";
    if (const std::string chosen = choice.Chosen(game.id); !chosen.empty()) return Bare(chosen);
    const std::vector<ServerListing> listed = servers.Servers(game.server_game);
    const ServerListing *automatic = AutomaticServer(listed);
    return automatic && automatic->official ? Bare(automatic->address) : "";
}

GameRecords::GameRecords(Sources sources, RoomCommunity::Get get, IGameCommunity &others)
    : sources_(std::move(sources)), get_(std::move(get)), others_(others) {
    worker_ = std::thread([this] { Work(); });
}

GameRecords::~GameRecords() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

CommunitySnapshot GameRecords::Snapshot(const std::string &game, const std::string &scope) {
    uint64_t revision = 0;
    auto none = CommunitySnapshot::NoBoard::None;
    std::optional<Leaderboard> own;
    if (const std::string address = sources_.address(game); !address.empty()) own = Own(address, game, scope, &none, &revision);
    if (!own) {
        CommunitySnapshot snap = others_.Snapshot(game, scope.find('/') == std::string::npos ? scope : ""); // one of ours says nothing there
        snap.no_board = none;
        return snap;
    }
    CommunitySnapshot snap = others_.Snapshot(game, std::string(kNoBoard));
    snap.board = std::move(own);
    snap.revision += revision;
    return snap;
}

// The board shown, as last known; nullopt while the server has not said that it has any.
std::optional<Leaderboard> GameRecords::Own(const std::string &address, const std::string &game, const std::string &scope, CommunitySnapshot::NoBoard *none,
                                            uint64_t *revision) {
    const std::string player = sources_.player();
    std::lock_guard lock(mutex_);
    Server &s = servers_[address];
    const auto now = Clock::now();
    if (s.asked == Clock::time_point{} || now - s.asked > kAskedLately) { // the page opens
        if (s.boards) s.boards_due = std::min(s.boards_due, s.boards_at + kGood);
        s.career_due = std::min(s.career_due, s.career_at + kGood);
        for (auto &[key, lines] : s.lines)
            if (lines.here) lines.due = std::min(lines.due, lines.at + kGood);
        news_ = true;
    }
    s.asked = now;
    if (s.player != player) s.player = player, s.career.reset(), s.career_due = {}, news_ = true;
    if (s.scope != scope) s.scope = scope, news_ = true;
    if (news_) wake_.notify_all();
    *revision = s.revision;
    if (!s.boards) {
        *none = s.away                                ? CommunitySnapshot::NoBoard::Away
                : s.boards_at == Clock::time_point{} ? CommunitySnapshot::NoBoard::Coming
                                                     : CommunitySnapshot::NoBoard::None;
        return std::nullopt;
    }

    const OwnScope at = ScopeOf(*s.boards, scope);
    Leaderboard b;
    b.game = game, b.kind = "own";
    b.boards = s.boards, b.board = at.board, b.period = at.period, b.scope = at.scope;
    b.title = b.Own()->title;
    const auto lines = s.lines.find(at.scope);
    if (lines == s.lines.end() || !lines->second.here) {
        b.lines = lines != s.lines.end() && lines->second.away ? Leaderboard::Lines::Away : Leaderboard::Lines::Coming;
        return b;
    }
    b.rows = lines->second.last.rows, b.total = lines->second.last.total;
    if (s.career)
        for (const CareerPlace &p : s.career->places) {
            if (p.board != b.Own()->id || p.period != at.period) continue;
            b.me.emplace();
            b.me->rank = p.place, b.me->name = s.career->name, b.me->value = p.value, b.me->also = p.also;
            break;
        }
    return b;
}

// Which boards a server has, asked now; null when it has none or did not say.
GameRecords::Boards GameRecords::AskBoards(const std::string &address) {
    const RoomCommunity::Answer a = get_(address + "/v1/boards");
    auto boards = a.status == 200 ? ParseOwnBoards(a.body) : std::nullopt;
    const bool busy = a.status == 408 || a.status == 429, none = !busy && a.status >= 200 && a.status < 500;
    if (!boards && !none) log::Info("records: {} answered {}", address, a.status);
    std::lock_guard lock(mutex_);
    Server &s = servers_[address];
    s.boards_at = Clock::now(), ++s.revision;
    s.away = !boards && !none;
    if (boards && !boards->empty()) {
        s.boards = std::make_shared<const std::vector<OwnBoard>>(std::move(*boards));
        s.boards_due = s.boards_at + kEvery;
    } else if (none) {
        s.boards = nullptr;
        s.boards_due = s.boards_at + kNone;
    } else { // the ones from before stay
        s.boards_due = s.boards_at + (busy ? std::chrono::duration_cast<Clock::duration>(kGood) : kAgain);
    }
    return s.away ? nullptr : s.boards;
}

std::optional<Career> GameRecords::CareerAt(const std::string &address, const std::string &name) {
    Boards boards;
    bool ask;
    {
        std::lock_guard lock(mutex_);
        const Server &s = servers_[address];
        ask = Clock::now() >= s.boards_due;
        if (!s.away) boards = s.boards;
    }
    if (ask) boards = AskBoards(address);
    if (!boards) return std::nullopt;
    const RoomCommunity::Answer a = get_(address + "/v1/players/" + UrlPart(name));
    return a.status == 200 ? ParseCareer(a.body, *boards) : std::nullopt;
}

// All the servers at once: one that is away costs no more than its own patience.
std::vector<GameStats> GameRecords::Careers(const std::string &name) {
    std::vector<GameStats> out;
    if (name.empty()) return out;
    std::vector<std::pair<std::string, std::future<std::optional<Career>>>> asked;
    for (const auto &[game, address] : sources_.careers())
        if (!address.empty()) asked.emplace_back(game, std::async(std::launch::async, [this, at = address, name] { return CareerAt(at, name); }));
    for (auto &[game, answer] : asked) {
        std::optional<Career> career = answer.get();
        if (!career || (career->places.empty() && career->facts.empty())) continue;
        GameStats s;
        s.game = game;
        if (!career->places.empty()) s.rank = career->places.front().place, s.of = career->places.front().of;
        s.career = std::move(career);
        out.push_back(std::move(s));
    }
    return out;
}

// What the page that shows a server's boards needs next: the boards, the lines of the one shown, the player's own career.
void GameRecords::Tend(const std::string &address) {
    bool boards_due;
    {
        std::lock_guard lock(mutex_);
        boards_due = Clock::now() >= servers_[address].boards_due;
    }
    if (boards_due) AskBoards(address);

    OwnBoard board;
    OwnScope at;
    std::string player;
    bool lines_due, career_due;
    Boards boards;
    {
        std::lock_guard lock(mutex_);
        const Server &s = servers_[address];
        if (!(boards = s.boards)) return;
        at = ScopeOf(*boards, s.scope);
        board = (*boards)[at.board];
        const auto now = Clock::now();
        const auto it = s.lines.find(at.scope);
        lines_due = it == s.lines.end() || now >= it->second.due;
        player = s.player;
        career_due = !player.empty() && now >= s.career_due;
    }
    if (lines_due) {
        const RoomCommunity::Answer a = get_(address + "/v1/boards/" + board.id + "?period=" + at.period + "&count=50");
        auto lines = a.status == 200 ? ParseOwnLines(a.body, board) : std::nullopt;
        if (!lines) log::Info("records: {} answered {} for {}", address, a.status, at.scope);
        std::lock_guard lock(mutex_);
        Server &s = servers_[address];
        Lines &kept = s.lines[at.scope];
        const auto now = Clock::now();
        kept.away = !lines;
        kept.due = now + (lines ? std::chrono::duration_cast<Clock::duration>(kEvery) : a.status == 429 ? std::chrono::duration_cast<Clock::duration>(kGood) : kAgain);
        if (lines) kept.last = std::move(*lines), kept.here = true, kept.at = now; // else the last ones stay
        ++s.revision;
    }
    if (career_due) {
        const RoomCommunity::Answer a = get_(address + "/v1/players/" + UrlPart(player));
        auto career = a.status == 200 ? ParseCareer(a.body, *boards) : std::nullopt;
        std::lock_guard lock(mutex_);
        Server &s = servers_[address];
        if (s.player != player) return; // another one signed in meanwhile
        const bool known = a.status == 200 || a.status == 404;
        s.career_at = Clock::now();
        s.career_due = s.career_at + (known ? std::chrono::duration_cast<Clock::duration>(kEvery) : std::chrono::duration_cast<Clock::duration>(kGood));
        if (known) s.career = std::move(career);
        ++s.revision;
    }
}

void GameRecords::Work() {
    for (;;) {
        std::vector<std::string> shown;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, std::chrono::seconds(1), [this] { return stop_ || news_; });
            if (stop_) return;
            news_ = false;
            const auto now = Clock::now();
            for (const auto &[address, s] : servers_)
                if (s.asked != Clock::time_point{} && now - s.asked <= kAskedLately) shown.push_back(address);
        }
        for (const std::string &address : shown) Tend(address);
    }
}

} // namespace infinity::core::online
