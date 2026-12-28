#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/identity/Session.h"

namespace infinity::core::online {

// The network's launcher API (id.infinitymp.dev/api/v1, portal/docs/launcher-api.md in infinity-infra): what the site
// shows of each game and player, for the signed-in player.

struct BoardRow {
    int rank = 0;
    std::string name, avatar;
    int vr = 0, races = -1;           // VR games (races -1: not counted)
    int points = 0, wins = 0, losses = 0, win_rate = 0;
    std::string grade;                // monthly ranked games
    int64_t value = 0;                // a game's own board: what its columns say (OwnBoard), and a short text beside it
    std::vector<int64_t> also;
    std::string note;
};

// What a number of a game's own board is: a count, or a time in milliseconds.
struct BoardColumn {
    std::string title;
    bool time = false;
};

// A leaderboard the game's own server keeps (GameRecords.h).
struct OwnBoard {
    std::string id, title, group;
    std::vector<BoardColumn> columns; // the first is a line's value, the next ones its also; never empty
    std::vector<std::string> periods; // "ever", "month", "week", as the server orders them; never empty
    bool checked = true;              // false: players reported their own results, and nobody could check them
};

// A ranked game's board ("singles", "doubles-fever"), each its own month.
struct BoardMode {
    std::string scope, name, rackets;
    bool doubles = false;
    int players = 0;
};

struct Leaderboard {
    std::string game, title, kind;    // kind: "vr" | "ranked" | "points" (a month's, RoomCommunity.h) | "own" (the game's server's)
    std::string scope, month;
    int page = 1, pages = 1, total = 0;
    std::vector<BoardRow> rows;
    std::optional<BoardRow> me;
    std::vector<BoardMode> modes;     // a ranked game's boards ("" none)
    int64_t at = 0;                   // when the newest stats behind it were taken, Unix seconds (0: not told); hourly

    // kind "own": all the boards of the game's server, the one shown and its period; scope is "<id>/<period>"
    std::shared_ptr<const std::vector<OwnBoard>> boards;
    size_t board = 0;
    std::string period;
    enum class Lines { Here, Coming, Away } lines = Lines::Here; // Away: they did not come, and none were kept
    bool old = false; // the server does not answer now: these are from when it last did
    const OwnBoard *Own() const { return boards && board < boards->size() ? &(*boards)[board] : nullptr; }
};

enum class PlaysOn { Pc = 1, Switch = 2, Ps5 = 3 }; // the network's numbers

struct LobbyPlayer {
    std::string name, avatar;
    PlaysOn on = PlaysOn::Pc; // as their game says of itself; the PC too when it does not, or says a number that is not here
    int count = 1;
};

struct Lobby {
    std::string state;                // "racing", "playing", "waiting" ... ("" unknown)
    std::string kind_name, state_name, course;
    std::string code, version;        // a player's own room, or a server of a game on the SDK: what joins it, and the version it is of ("" neither)
    int capacity = 0, taken = 0, more_players = 0;
    std::vector<LobbyPlayer> players;
};

struct Lobbies {
    bool supported = false, known = false; // known: the lobby server reported lately
    bool rooms = false;                    // they are players' own rooms: only those in them are counted
    int online = 0, in_lobbies = 0, searching = 0;
    std::vector<Lobby> lobbies;
    std::vector<LobbyPlayer> idle;
};

// A track's best time: the game's (with who holds it) or one player's (with their place on it).
struct TrackRecord {
    uint32_t course = 0;      // the game's id for the track
    std::string name;
    int msec = 0;             // 0: nobody has set a time
    std::string holder, avatar;
    int rank = 0;             // a player's place on the track (0: not told)
};
// Every track of a game, in the game's order.
struct TrackBoard {
    std::string game;
    std::vector<TrackRecord> tracks;
    int64_t at = 0;                   // as Leaderboard::at
};

// A player's place on a VR game's leaderboard, and their times on its tracks.
// A fighting game's mastery (SmashMP): points, games and wins, and the place among the players with points (0: none
// yet), overall and on each fighter, the most points first.
struct FighterMastery {
    std::string fighter, name; // the server's id ("mario") and its name ("Mario"; "" not given: the id stands for it)
    int points = 0, games = 0, wins = 0, place = 0, of = 0;
};
struct Mastery {
    int points = 0, games = 0, wins = 0, place = 0, of = 0;
    std::vector<FighterMastery> fighters;
};

// A player's career on a game's own server: where they stand on its leaderboards, and whatever else it tells of them.
struct CareerPlace {
    std::string board, title, group, period; // the board's id, its words, "ever" | "month" | "week"
    std::vector<BoardColumn> columns;        // as OwnBoard's
    int place = 0, of = 0;
    int64_t value = 0;
    std::vector<int64_t> also;
};
struct CareerFact {
    std::string title, group, text; // text "": the value
    int64_t value = 0;
    bool time = false;
};
struct Career {
    std::string name;
    std::vector<CareerPlace> places;
    std::vector<CareerFact> facts;
};

struct GameStats {
    std::string game, title;
    int rank = 0, of = 0, vr = 0, races = -1; // rank 0: no place yet; races -1: not counted
    std::optional<std::vector<TrackRecord>> tracks; // nullopt: not known (the game has none, or they did not come)
    int page = 0;                             // the leaderboard's page with the player (50 a page)
    int64_t at = 0;                           // as Leaderboard::at
    std::optional<Mastery> mastery;           // a fighting game's (rank and of are its place); nullopt: another game
    std::optional<Career> career{};           // from the game's own server (rank and of are its first place); nullopt: from the portal
};

// A month of a ranked mode, as the player stands in it (this month) or ended it.
struct RankedMonth {
    std::string month, grade;  // "2026-12", "C-" .. "S+"
    int points = 0, rank = 0, of = 0, wins = 0, losses = 0, quits = 0;
    float progress = -1;       // 0..1 toward the next grade; below 0: none (S+)
};

// A ranked mode the player played ("singles", "doubles-fever").
struct RankedMode {
    std::string mode, name, rackets;
    bool doubles = false;
    std::optional<RankedMonth> current; // null: not ranked this month
    std::vector<RankedMonth> history;   // up to 12 earlier months, newest first
};

// A monthly ranked game (Mario Tennis Fever) and the modes the player played.
struct RankedGame {
    std::string game, title;
    std::vector<RankedMode> modes;
};

struct ProfileFriend {
    std::string name, avatar;
    std::string state, game, game_name; // only in the player's own list: state "playing" | "online" | "offline"
};

struct Profile {
    std::string name, avatar, relation; // relation: owner | friend | member
    bool online = false;
    std::string playing_game;           // the portal's game id ("mkwmp"; "" when not playing)
    std::string playing_title, playing_state, playing_course;
    bool in_lobby = false;              // false while online on an official server in no lobby
    std::vector<GameStats> stats;
    std::vector<RankedGame> ranked;
    bool friends_visible = false;       // the owner's choice lets this player see the list
    std::vector<ProfileFriend> friends;
};

// The error of a call made with nobody signed in: nothing was asked.
inline constexpr std::string_view kNotSignedIn = "NOT_SIGNED_IN";

template <typename T> struct PortalResult {
    int status = 0;    // 0: no answer
    std::string error; // the portal's words
    std::optional<T> value;
};

// A game's lobby that opened (GET /api/v1/alerts), with how many are in it.
struct LobbyAlert {
    int64_t seq = 0, at = 0; // its place in the list; Unix seconds
    std::string game;        // its network id
    int players = 0;
};
struct AlertList {
    int64_t seq = 0; // the list's end: asked for the ones after it the next time
    int every = 30;  // seconds until then
    std::vector<std::string> follows; // the games the player follows on the site
    std::vector<LobbyAlert> alerts;
};

// Why a player is reported to Infinity's moderators.
enum class ReportReason { Cheating, OffensiveName, Harassment, Other };
// As the portal takes it: "cheating", "offensive-name", "harassment", "other".
std::string_view ReportReasonId(ReportReason reason);
// The body of a report: {"name":..., "reason":...}. Pure.
std::string ReportBody(const std::string &name, ReportReason reason);

class IPortalApi {
  public:
    virtual ~IPortalApi() = default;
    // Blocking: a worker's calls.
    virtual PortalResult<Leaderboard> Board(const std::string &game, const std::string &scope, int page) = 0; // scope "": the game's first
    // The best time on every track. A portal that has none for the game answers with no value (status 200 or 404).
    virtual PortalResult<TrackBoard> Tracks(const std::string &game) = 0;
    virtual PortalResult<Lobbies> LiveLobbies(const std::string &game) = 0;
    virtual PortalResult<Profile> PlayerProfile(const std::string &name) = 0; // "" the player's own
    // A player in one game with track records: their place (rank 0: none yet) and their times.
    virtual PortalResult<GameStats> PlayerGame(const std::string &game, const std::string &name) = 0;
    // POST /api/v1/reports: a player reported as the signed-in one; value true once the portal took it.
    virtual PortalResult<bool> ReportPlayer(const std::string &name, ReportReason reason) = 0;
};

// The answers' JSON. Pure.
std::optional<Leaderboard> ParseLeaderboard(std::string_view json);
std::optional<TrackBoard> ParseTrackBoard(std::string_view json); // nullopt without "tracks" (a portal that has none yet)
std::optional<Lobbies> ParseLobbies(std::string_view json);
std::optional<Profile> ParseProfile(std::string_view json);
std::optional<GameStats> ParsePlayerGame(std::string_view json); // nullopt without "tracks"
std::optional<AlertList> ParseAlerts(std::string_view json); // kinds of alert this launcher does not know are left out
// A token's expiry (its payload's exp, Unix seconds); 0 when it cannot be read.
int64_t TokenExpiry(std::string_view token);
// A time as the games show it: 87998 is "1:27.998". Pure.
std::string RaceTime(int msec);
// The tracks with a time, the fastest first. Pure.
std::vector<TrackRecord> FastestFirst(std::vector<TrackRecord> tracks);

class PortalApi final : public IPortalApi {
  public:
    PortalApi(identity::IIdentityTokens &tokens, std::string origin = "https://id.infinitymp.dev")
        : tokens_(tokens), origin_(std::move(origin)) {}
    PortalResult<Leaderboard> Board(const std::string &game, const std::string &scope, int page) override;
    PortalResult<TrackBoard> Tracks(const std::string &game) override;
    PortalResult<Lobbies> LiveLobbies(const std::string &game) override;
    PortalResult<Profile> PlayerProfile(const std::string &name) override;
    PortalResult<GameStats> PlayerGame(const std::string &game, const std::string &name) override;
    PortalResult<bool> ReportPlayer(const std::string &name, ReportReason reason) override;
    // GET /api/v1/status: the network's games and servers, as JSON (ParseStatus).
    PortalResult<std::string> Status() { return Get("/api/v1/status"); }
    // GET /api/v1/alerts: the lobbies opened after that place in the list, those that are still there; without one, only where it ends.
    PortalResult<AlertList> Alerts(std::optional<int64_t> after);

  private:
    // GET origin + path with the token; the body of a 200 (status and the error's words otherwise)
    PortalResult<std::string> Get(const std::string &path);
    // POST origin + path with the token and a JSON body; the body of a 2xx (status and the error's words otherwise)
    PortalResult<std::string> Post(const std::string &path, const std::string &payload);
    std::string Token(bool fresh);

    identity::IIdentityTokens &tokens_;
    std::string origin_;
    std::mutex mutex_;
    std::string token_;
    int64_t expires_ = 0;
};

} // namespace infinity::core::online