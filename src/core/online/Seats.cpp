#include "core/online/Seats.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <thread>

extern "C" {
#include "seatapi.h"
}

namespace infinity::core::online {

namespace {

identity::ApiStatus ToStatus(const SeatApiResult &r) {
    identity::ApiStatus s;
    s.status = r.status;
    s.retry_after = r.retry_after;
    s.code = r.code;
    s.message = r.message;
    return s;
}

SeatView ToView(const SeatApiView &v) {
    SeatView out;
    out.id = v.session_id;
    out.key = v.session_key;
    out.ticket = v.ticket;
    out.position = v.position;
    out.next_poll_ms = v.next_poll_ms;
    return out;
}

// Waits ms, or less when cancelled. true: cancelled.
bool Sleep(int ms, const std::atomic<bool> &cancelled) {
    for (int waited = 0; waited < ms; waited += 100) {
        if (cancelled) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return cancelled.load();
}

} // namespace

identity::ApiResult<SeatLobby> NplnSeatApi::Status(const std::string &server) {
    SeatApiStatus status{};
    identity::ApiResult<SeatLobby> out;
    out.status = ToStatus(seatapi_status(server.c_str(), &status));
    out.value.address = status.lobby;
    if (status.lobby_ca) out.value.certificate = status.lobby_ca;
    std::free(status.lobby_ca);
    return out;
}

identity::ApiResult<SeatView> NplnSeatApi::Join(const std::string &server, const std::string &identity_token) {
    SeatApiView view{};
    identity::ApiResult<SeatView> out;
    out.status = ToStatus(seatapi_join_token(server.c_str(), identity_token.c_str(), &view));
    out.value = ToView(view);
    return out;
}

identity::ApiResult<SeatView> NplnSeatApi::Poll(const std::string &server, const std::string &id, const std::string &key) {
    SeatApiView view{};
    identity::ApiResult<SeatView> out;
    out.status = ToStatus(seatapi_poll(server.c_str(), id.c_str(), key.c_str(), &view));
    out.value = ToView(view);
    return out;
}

void NplnSeatApi::Leave(const std::string &server, const std::string &id, const std::string &key) {
    seatapi_leave(server.c_str(), id.c_str(), key.c_str());
}

std::optional<HeldSeat> SeatTaker::Take(const std::string &server, const std::function<void(int position)> &in_line,
                                        const std::atomic<bool> &cancelled, std::string *error) {
    auto fail = [&](std::string code) -> std::optional<HeldSeat> {
        if (error) *error = code.empty() ? "SERVER_OFFLINE" : std::move(code);
        return std::nullopt;
    };
    const auto status = api_.Status(server);
    if (!status.status.Ok() || status.value.address.empty()) return fail(status.status.Offline() ? "SERVER_OFFLINE" : status.status.code);
    const auto token = tokens_.IdentityToken(server);
    if (!token.status.Ok()) return fail(token.status.code);
    const auto joined = api_.Join(server, token.value);
    if (!joined.status.Ok()) return fail(joined.status.Offline() ? "SERVER_OFFLINE" : joined.status.code);

    HeldSeat seat{server, status.value, joined.value};
    // the id becomes part of an address
    if (seat.view.id.empty() || !std::all_of(seat.view.id.begin(), seat.view.id.end(), [](unsigned char c) { return std::isalnum(c); }))
        return fail("SERVER_OFFLINE");
    while (seat.view.ticket.empty()) {
        if (in_line) in_line(seat.view.position);
        // as the server asks, within reason; a server that did not answer is asked again in 10 s
        if (Sleep(std::clamp(seat.view.next_poll_ms, 1000, 30000), cancelled)) {
            Leave(seat);
            return fail("CANCELLED");
        }
        const auto polled = api_.Poll(server, seat.view.id, seat.view.key);
        if (polled.status.Ok()) {
            const SeatView before = seat.view; // a poll's view has no key
            seat.view = polled.value;
            seat.view.id = before.id;
            seat.view.key = before.key;
        } else if (polled.status.code == "SESSION_NOT_FOUND" || polled.status.code == "UNAUTHORIZED") {
            return fail(polled.status.code); // the server ended the place in line
        } else {
            seat.view.next_poll_ms = 10000;
        }
    }
    return seat;
}

} // namespace infinity::core::online
