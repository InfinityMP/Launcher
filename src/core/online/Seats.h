#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <string>

#include "core/identity/IdentityApi.h"
#include "core/identity/Session.h"

namespace infinity::core::online {

// What a seat server says of the lobby its seats lead to.
struct SeatLobby {
    std::string address;     // "host:port" of the game server
    std::string certificate; // PEM the lobby's TLS answers with; "" none
};

// A seat, or a place in line for one, as the server's view of it says.
struct SeatView {
    std::string id, key;     // the key only after a join
    std::string ticket;      // "" while in line
    int position = 0;        // in line; 0 seated
    int next_poll_ms = 0;
};

// The seat routes of a game server (NPLN /seat/v1). Blocking calls; any thread.
class ISeatApi {
  public:
    virtual ~ISeatApi() = default;
    virtual identity::ApiResult<SeatLobby> Status(const std::string &server) = 0;
    virtual identity::ApiResult<SeatView> Join(const std::string &server, const std::string &identity_token) = 0;
    virtual identity::ApiResult<SeatView> Poll(const std::string &server, const std::string &id, const std::string &key) = 0;
    virtual void Leave(const std::string &server, const std::string &id, const std::string &key) = 0;
};

// ISeatApi over the npln core's seatapi (the calls the Infinity mods make).
class NplnSeatApi final : public ISeatApi {
  public:
    identity::ApiResult<SeatLobby> Status(const std::string &server) override;
    identity::ApiResult<SeatView> Join(const std::string &server, const std::string &identity_token) override;
    identity::ApiResult<SeatView> Poll(const std::string &server, const std::string &id, const std::string &key) override;
    void Leave(const std::string &server, const std::string &id, const std::string &key) override;
};

// A seat taken on a server: what a game is handed to play on it.
struct HeldSeat {
    std::string server; // the seat server's base URL
    SeatLobby lobby;
    SeatView view;      // seated: view.ticket is set
};

// Takes a seat for the signed-in player: an identity token for the server from the Identity Provider, then a seat
// or a place in line, kept until the server gives the seat.
class SeatTaker {
  public:
    SeatTaker(ISeatApi &api, identity::IIdentityTokens &tokens) : api_(api), tokens_(tokens) {}

    // Blocking. in_line: the place in line at every answer while waiting. nullopt with error set to the refusal's
    // code (NOT_SIGNED_IN, PRIVACY_REQUIRED, SERVER_OFFLINE, CANCELLED, ...) when there is no seat; a place taken
    // is given back then.
    std::optional<HeldSeat> Take(const std::string &server, const std::function<void(int position)> &in_line,
                                 const std::atomic<bool> &cancelled, std::string *error);
    void Leave(const HeldSeat &seat) { api_.Leave(seat.server, seat.view.id, seat.view.key); }

  private:
    ISeatApi &api_;
    identity::IIdentityTokens &tokens_;
};

} // namespace infinity::core::online
