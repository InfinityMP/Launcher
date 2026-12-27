#include "core/online/GameRecords.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <system_error>
#include <thread>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/online/Untrusted.h"

namespace infinity::core::online {

namespace json = core::games::json;

namespace {

using Clock = GameRecords::Clock;
using Boards = std::shared_ptr<const std::vector<OwnBoard>>;

constexpr auto kEvery = std::chrono::minutes(5);        // while a page shows them
constexpr auto kGood = std::chrono::minutes(1);         // an answer's age at which a page that opens asks again
constexpr auto kAgain = std::chrono::seconds(15);       // after a failure
constexpr auto kNone = std::chrono::minutes(10);        // a server that has none: it may be a newer one by then
constexpr auto kAskedLately = std::chrono::seconds(30); // a page that did not ask for so long opens anew
constexpr auto kCareersWait = std::chrono::seconds(3);  // for all the servers a profile asks

constexpr size_t kMaxBoards = 500, kMaxColumns = 5, kMaxLines = 100, kMaxPlaces = 500, kMaxFacts = 64;
constexpr size_t kMaxId = 32, kMaxTitle = 4 * 48, kMaxNote = 4 * 32, kMaxText = 4 * 48, kMaxName = 96; // bytes, four to a character
constexpr size_t kMaxCareers = 64; // kept of each server
constexpr int kAtOnce = 4;         // careers one server is asked for at the same time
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

std::string Lower(std::string name) { // a gamertag is ASCII
    for (char &c : name)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return name;
}

template <class T> Clock::time_point In(Clock::time_point now, T time) { return now + std::chrono::duration_cast<Clock::duration>(time); }

// On a thread of its own that nobody waits for: work holds all it needs. False: there is no thread to be had.
template <class F> bool Apart(F work) {
    try {
        std::thread(std::move(work)).detach();
        return true;
    } catch (const std::system_error &) {
        return false;
    }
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
        if (!json::Get(v, "periods")) b.periods.emplace_back(kPeriods[0]);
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
        r.name = CleanText(json::Str(v, "name"), kMaxName);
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
    out.name = CleanText(json::Str(doc.Root(), "name"), kMaxName);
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

std::optional<std::string> RoomRecords(const games::InfinityProfile &game, IServerDirectory &servers) {
    if (!game.rooms) return std::nullopt;
    const std::optional<std::string> listed = game.server_game.empty() ? std::nullopt : servers.Records(game.server_game);
    if (listed) return Bare(*listed);
    return game.rooms->records.empty() ? std::nullopt : std::optional(Bare(game.rooms->records));
}

std::string RecordsAddress(const games::InfinityProfile &game, games::IOnlineChoice &online, IServerDirectory &servers) {
    if (const auto own = RoomRecords(game, servers)) return *own;
    return Bare(online.For(game).server);
}

std::string CareerAddress(const games::InfinityProfile &game, const IServerChoice &choice, IServerDirectory &servers) {
    if (const auto own = RoomRecords(game, servers)) return *own;
    if (game.server_game.empty()) return "";
    if (const std::string chosen = choice.Chosen(game.id); !chosen.empty()) return Bare(chosen);
    const std::vector<ServerListing> listed = servers.Servers(game.server_game);
    const ServerListing *automatic = AutomaticServer(listed);
    return automatic && automatic->official ? Bare(automatic->address) : "";
}

struct GameRecords::Server {
    struct Lines {
        BoardLines last;
        bool here = false, away = false; // away: the last ask failed
        Clock::time_point at{}, due{};
    };
    struct Known {
        std::optional<Career> career; // none: the server knows nothing of them
        Clock::time_point at{}, due{};
    };
    Boards boards;     // null: it has none, or never answered
    bool away = false; // the last ask for them failed
    bool busy = false; // a thread asks it for the page
    int asking = 0;    // and so many for profiles
    std::string scope, player;            // the board shown, and whose place on it
    std::map<std::string, Lines> lines;   // by scope
    std::map<std::string, Known> careers; // by the gamertag in lower case
    Clock::time_point asked{}, boards_at{}, boards_due{};
    uint64_t revision = 0;

    enum class Need { Nothing, Boards, Lines, Career };
    // What the page needs next. A server that is away is not asked for the rest.
    Need Next(Clock::time_point now) const {
        if (now >= boards_due) return Need::Boards;
        if (!boards || away) return Need::Nothing;
        if (const auto it = lines.find(ScopeOf(*boards, scope).scope); it == lines.end() || now >= it->second.due) return Need::Lines;
        if (player.empty()) return Need::Nothing;
        const auto it = careers.find(Lower(player));
        return it == careers.end() || now >= it->second.due ? Need::Career : Need::Nothing;
    }
};

struct GameRecords::State {
    RoomCommunity::Get get;
    std::function<Clock::time_point()> now;
    std::mutex mutex; // over what follows; never held while a server is asked
    std::map<std::string, Server> servers; // by address
    bool stop = false;
};

GameRecords::GameRecords(Sources sources, RoomCommunity::Get get, IGameCommunity &others, std::function<Clock::time_point()> now)
    : sources_(std::move(sources)), others_(others), state_(std::make_shared<State>()) {
    state_->get = std::move(get), state_->now = std::move(now);
}

GameRecords::~GameRecords() {
    std::lock_guard lock(state_->mutex);
    state_->stop = true;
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
    const std::string player = sources_.player(game);
    std::lock_guard lock(state_->mutex);
    Server &s = state_->servers[address];
    const auto now = state_->now();
    if (s.asked == Clock::time_point{} || now - s.asked > kAskedLately) { // the page opens
        s.boards_due = std::min(s.boards_due, In(s.boards_at, kGood));
        for (auto &[key, known] : s.careers) known.due = std::min(known.due, In(known.at, kGood));
        for (auto &[key, lines] : s.lines)
            if (lines.here) lines.due = std::min(lines.due, In(lines.at, kGood));
    }
    s.asked = now, s.player = player, s.scope = scope;
    if (!s.busy && s.Next(now) != Server::Need::Nothing) s.busy = Apart([state = state_, address] { Tend(*state, address); });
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
        b.lines = s.away || (lines != s.lines.end() && lines->second.away) ? Leaderboard::Lines::Away : Leaderboard::Lines::Coming;
        return b;
    }
    b.old = s.away || lines->second.away;
    b.rows = lines->second.last.rows, b.total = lines->second.last.total;
    const auto known = s.careers.find(Lower(player));
    if (player.empty() || known == s.careers.end() || !known->second.career) return b;
    for (const CareerPlace &p : known->second.career->places) {
        if (p.board != b.Own()->id || p.period != at.period) continue;
        b.me.emplace();
        b.me->rank = p.place, b.me->name = known->second.career->name, b.me->value = p.value, b.me->also = p.also;
        break;
    }
    return b;
}

// Which boards a server has, asked now; null when it has none or did not say.
Boards GameRecords::AskBoards(State &state, const std::string &address) {
    const RoomCommunity::Answer a = state.get(address + "/v1/boards");
    auto boards = a.status == 200 ? ParseOwnBoards(a.body) : std::nullopt;
    std::lock_guard lock(state.mutex);
    if (state.stop) return nullptr;
    Server &s = state.servers[address];
    // It says that it has none. Or it answers something else, as one from before all this does; but one that had some a
    // moment ago is only out of order.
    const bool busy = a.status == 408 || a.status == 429;
    const bool none = a.status == 404 || a.status == 410 || (boards && boards->empty()) || (!boards && !s.boards && !busy && a.status >= 200 && a.status < 500);
    s.boards_at = state.now(), ++s.revision;
    s.away = !none && !boards;
    if (none) {
        s.boards = nullptr;
        s.boards_due = In(s.boards_at, kNone);
    } else if (boards) {
        s.boards = std::make_shared<const std::vector<OwnBoard>>(std::move(*boards));
        s.boards_due = In(s.boards_at, kEvery);
    } else { // the ones from before stay
        log::Info("records: {} answered {}", address, a.status);
        s.boards_due = busy ? In(s.boards_at, kGood) : In(s.boards_at, kAgain);
    }
    return s.away ? nullptr : s.boards;
}

void GameRecords::AskCareer(State &state, const std::string &address, const std::string &name, const std::vector<OwnBoard> &boards) {
    const RoomCommunity::Answer a = state.get(address + "/v1/players/" + UrlPart(name));
    auto career = a.status == 200 ? ParseCareer(a.body, boards) : std::nullopt;
    std::lock_guard lock(state.mutex);
    if (state.stop) return;
    Server &s = state.servers[address];
    const std::string key = Lower(name);
    if (s.careers.size() >= kMaxCareers && !s.careers.contains(key))
        s.careers.erase(std::min_element(s.careers.begin(), s.careers.end(), [](const auto &x, const auto &y) { return x.second.at < y.second.at; }));
    Server::Known &known = s.careers[key];
    const bool said = a.status == 200 || a.status == 404;
    known.at = state.now(), known.due = said ? In(known.at, kEvery) : In(known.at, kGood);
    if (said) known.career = std::move(career); // else the last one stays
    ++s.revision;
}

std::optional<Career> GameRecords::CareerAt(State &state, const std::string &address, const std::string &name) {
    const std::string key = Lower(name);
    const auto last = [&](const Server &s) {
        const auto it = s.careers.find(key);
        return it == s.careers.end() ? std::nullopt : it->second.career;
    };
    Boards boards;
    bool ask;
    {
        std::lock_guard lock(state.mutex);
        Server &s = state.servers[address];
        const auto now = state.now();
        const auto it = s.careers.find(key);
        const bool fresh = it != s.careers.end() && now - it->second.at < kGood;
        if (state.stop || fresh || s.asking >= kAtOnce) return last(s);
        ask = now >= s.boards_due;
        if (!s.away) boards = s.boards;
        ++s.asking;
    }
    if (ask) boards = AskBoards(state, address);
    if (boards) AskCareer(state, address, name, *boards);
    std::lock_guard lock(state.mutex);
    Server &s = state.servers[address];
    --s.asking;
    return last(s);
}

std::vector<GameStats> GameRecords::Careers(const std::string &name) {
    std::vector<GameStats> out;
    if (name.empty()) return out;
    std::vector<std::pair<std::string, std::string>> asked = sources_.careers();
    std::erase_if(asked, [](const auto &a) { return a.second.empty(); });
    struct Answers {
        std::mutex mutex;
        std::condition_variable came;
        size_t left = 0;
        std::vector<std::optional<Career>> careers;
    };
    const auto answers = std::make_shared<Answers>();
    answers->left = asked.size(), answers->careers.resize(asked.size());
    { // what is known from before, for those that take too long
        std::lock_guard lock(state_->mutex);
        for (size_t i = 0; i < asked.size(); ++i) {
            const Server &s = state_->servers[asked[i].second];
            if (const auto it = s.careers.find(Lower(name)); it != s.careers.end()) answers->careers[i] = it->second.career;
        }
    }
    for (size_t i = 0; i < asked.size(); ++i) {
        const auto one = [state = state_, answers, address = asked[i].second, name, i] {
            std::optional<Career> career = CareerAt(*state, address, name);
            std::lock_guard lock(answers->mutex);
            answers->careers[i] = std::move(career);
            --answers->left;
            answers->came.notify_all();
        };
        if (Apart(one)) continue;
        std::lock_guard lock(answers->mutex);
        --answers->left;
    }
    std::unique_lock lock(answers->mutex);
    answers->came.wait_for(lock, kCareersWait, [&] { return answers->left == 0; });
    for (size_t i = 0; i < asked.size(); ++i) {
        std::optional<Career> &career = answers->careers[i];
        if (!career || (career->places.empty() && career->facts.empty())) continue;
        GameStats s;
        s.game = asked[i].first;
        if (!career->places.empty()) s.rank = career->places.front().place, s.of = career->places.front().of;
        s.career = *career;
        out.push_back(std::move(s));
    }
    return out;
}

// Asks a server for all the page needs of it, one after another.
void GameRecords::Tend(State &state, const std::string &address) {
    for (;;) {
        Server::Need need;
        Boards boards;
        OwnBoard board;
        OwnScope at;
        std::string player;
        {
            std::lock_guard lock(state.mutex);
            Server &s = state.servers[address];
            need = s.Next(state.now());
            if (state.stop || need == Server::Need::Nothing) {
                s.busy = false;
                return;
            }
            if ((boards = s.boards)) at = ScopeOf(*boards, s.scope), board = (*boards)[at.board];
            player = s.player;
        }
        if (need == Server::Need::Boards) {
            AskBoards(state, address);
        } else if (need == Server::Need::Career) {
            AskCareer(state, address, player, *boards);
        } else {
            const RoomCommunity::Answer a = state.get(address + "/v1/boards/" + board.id + "?period=" + at.period + "&count=50");
            auto lines = a.status == 200 ? ParseOwnLines(a.body, board) : std::nullopt;
            std::lock_guard lock(state.mutex);
            if (state.stop) return;
            if (!lines) log::Info("records: {} answered {} for {}", address, a.status, at.scope);
            Server &s = state.servers[address];
            Server::Lines &kept = s.lines[at.scope];
            const auto now = state.now();
            kept.away = !lines;
            kept.due = lines ? In(now, kEvery) : a.status == 429 ? In(now, kGood) : In(now, kAgain);
            if (lines) kept.last = std::move(*lines), kept.here = true, kept.at = now; // else the last ones stay
            ++s.revision;
        }
    }
}

} // namespace infinity::core::online