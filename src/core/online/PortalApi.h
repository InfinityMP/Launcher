#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/identity/Session.h"

namespace infinity::core::online {

// The portal's launcher API (infinity.anarqz.dev/api/v1, portal/docs/launcher-api.md in infinity-infra): what the site
// shows of each game and player, for the signed-in player.

struct BoardRow {
    int rank = 0;
    std::string name, avatar;
    int vr = 0, races = -1;           // VR games (races -1: not counted)
    int points = 0, wins = 0, losses = 0, win_rate = 0;
    std::string grade;                // monthly ranked games
};

// A ranked game's board ("singles", "doubles-fever"), each its own month.
struct BoardMode {
    std::string scope, name, rackets;
    bool doubles = false;
    int players = 0;
};

struct Leaderboard {
    std::string game, title, kind;    // kind: "vr" | "ranked"
    std::string scope, month;
    int page = 1, pages = 1, total = 0;
    std::vector<BoardRow> rows;
    std::optional<BoardRow> me;
    std::vector<BoardMode> modes;     // a ranked game's boards ("" none)
};

struct LobbyPlayer {
    std::string name, avatar;
    int count = 1;
};

struct Lobby {
    std::string state;                // "racing", "playing", "waiting" ... ("" unknown)
    std::string kind_name, state_name, course;
    int capacity = 0, taken = 0, more_players = 0;
    std::vector<LobbyPlayer> players;
};

struct Lobbies {
    bool supported = false, known = false; // known: the lobby server reported lately
    int online = 0, in_lobbies = 0, searching = 0;
    std::vector<Lobby> lobbies;
    std::vector<LobbyPlayer> idle;
};

// A player's place on a VR game's leaderboard.
struct GameStats {
    std::string game, title;
    int rank = 0, of = 0, vr = 0, races = -1; // races -1: not counted
    int page = 0;                             // the leaderboard's page with the player (50 a page)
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

template <typename T> struct PortalResult {
    int status = 0;    // 0: no answer
    std::string error; // the portal's words
    std::optional<T> value;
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
    virtual PortalResult<Lobbies> LiveLobbies(const std::string &game) = 0;
    virtual PortalResult<Profile> PlayerProfile(const std::string &name) = 0; // "" the player's own
    // POST /api/v1/reports: a player reported as the signed-in one; value true once the portal took it.
    virtual PortalResult<bool> ReportPlayer(const std::string &name, ReportReason reason) = 0;
};

// The answers' JSON. Pure.
std::optional<Leaderboard> ParseLeaderboard(std::string_view json);
std::optional<Lobbies> ParseLobbies(std::string_view json);
std::optional<Profile> ParseProfile(std::string_view json);
// A token's expiry (its payload's exp, Unix seconds); 0 when it cannot be read.
int64_t TokenExpiry(std::string_view token);

class PortalApi final : public IPortalApi {
  public:
    PortalApi(identity::IIdentityTokens &tokens, std::string origin = "https://infinity.anarqz.dev")
        : tokens_(tokens), origin_(std::move(origin)) {}
    PortalResult<Leaderboard> Board(const std::string &game, const std::string &scope, int page) override;
    PortalResult<Lobbies> LiveLobbies(const std::string &game) override;
    PortalResult<Profile> PlayerProfile(const std::string &name) override;
    PortalResult<bool> ReportPlayer(const std::string &name, ReportReason reason) override;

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