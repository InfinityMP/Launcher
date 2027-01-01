#pragma once

// The player's account of somebody else's service, as a game's infinity.json describes it (WebSignIn): the launcher knows none by name.
// The sign-in is in the player's browser, which comes back to this computer (http://127.0.0.1:{port}/callback?state=...&refresh_token=...,
// or error_description=...). The refresh token gets a session ({"refresh_token"} answered with access_token, refresh_token and
// expires_in), and the session a ticket for the game's server.
//
// The refresh token changes each time it is used. It is kept in the system's protected store, and never logged. How the session is
// renewed, kept and given up follows OpenSmash.Core/Account.cs and OnlinePass.cs of OpenSmash-Ultimate
// (https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate at 29ecfcc5, GPL-3.0-or-later).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/games/GameAccount.h"
#include "core/games/GameDescriptor.h"
#include "core/shares/SecretStore.h"

namespace infinity::core::games {

// A service's answer to a POST: the HTTP status (0 no answer) and the body.
struct WebAnswer {
    int status = 0;
    std::string body;
};
// bearer: "" none.
using WebPost = std::function<WebAnswer(const std::string &url, const std::map<std::string, std::string> &headers, const std::string &bearer, const std::string &json)>;
WebAnswer PostWeb(const std::string &url, const std::map<std::string, std::string> &headers, const std::string &bearer, const std::string &json);

// What the sign-in page's browser came back with: one of the two, or nothing (a request that is not the sign-in's).
struct WebReturn {
    std::string refresh_token, error;
};
WebReturn WebReturnFrom(const std::string &request_line, const std::string &state);
// The service itself says the session is over; a network's own page, or a request it did not understand, does not.
bool SessionEnded(const WebAnswer &answer);

// What a ticket says of itself by its format ("{account}|{name}|{expires}|{issued}"): each part runs to the sign after it, and those at
// the end can be missing. nullopt: it is not one of that format, or has a sign no ticket has.
std::optional<std::map<std::string, std::string>> TicketParts(const std::string &format, const std::string &ticket);
// When the next one is due: at half of its life, between two minutes (a game has to be seen running by then) and half an hour; 5
// minutes when it does not say.
std::chrono::milliseconds TicketRenewal(const std::map<std::string, std::string> &parts);

// Signs in, keeps the session and gets tickets; each call returns at once, but NewTicket.
class WebAccount final : public IGameAccount {
  public:
    // service: its name, for the player. key: the session's in the store.
    WebAccount(std::string service, WebSignIn how, std::shared_ptr<shares::ISecretStore> secrets, std::string key, WebPost post = PostWeb,
               std::chrono::milliseconds patience = std::chrono::minutes(10));
    ~WebAccount() override;
    WebAccount(const WebAccount &) = delete;
    WebAccount &operator=(const WebAccount &) = delete;

    std::string Service() const override { return service_; }
    GameAccountSnapshot Snapshot() const override;
    std::string SignIn(SignInPages pages) override;
    void CancelSignIn() override;
    void SignOut() override;
    std::string AccountPage() const override;

    // Blocking: a new ticket for the service's servers; signed_out: there is no session to ask for one with.
    struct Ticket {
        std::string text; // "" none
        std::chrono::milliseconds next{}; // until the next one
        bool signed_out = false;
    };
    Ticket NewTicket();

  private:
    enum class Got { Yes, Ended, NoAnswer };
    struct Session {
        std::string refresh, access, name;
        std::chrono::steady_clock::time_point access_until{};
    };
    void Work(); // the sign-ins and sign-outs, one after another
    void Do(std::function<void()> job);
    void FinishSignIn(const std::string &refresh, uint64_t mine);
    void Fail(uint64_t mine, std::string error, std::string detail = {});
    // With asking_ held: a session from the refresh token, kept when nobody signed out or in meanwhile.
    Got Renew(std::string refresh, uint64_t mine);
    Ticket TicketFor(uint64_t mine);
    void Keep(const Session &session);   // with mutex_ held
    std::optional<Session> Kept() const; // what the store has
    std::optional<Session> Newer() const; // with mutex_ held: one another launcher of this player put there since
    void Forget(std::string error);      // with mutex_ held

    WebAnswer Ask(const std::string &url, const std::string &bearer, const std::string &json) const { return post_(url, how_.headers, bearer, json); }

    const std::string service_;
    const WebSignIn how_;
    std::shared_ptr<shares::ISecretStore> secrets_;
    const std::string key_;
    WebPost post_;
    std::chrono::milliseconds patience_;
    std::mutex asking_; // one question about the session at a time: a refresh token used twice can end it
    mutable std::mutex mutex_;
    Session session_;
    std::string seen_; // the store's refresh token as this launcher last read or wrote it: an older one than session_'s when it could not be kept
    GameAccountSnapshot shown_;
    uint64_t generation_ = 0; // a sign-in or sign-out: an answer on its way from before is nobody's
    std::shared_ptr<std::atomic<bool>> cancelled_; // of the sign-in in the browser
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    bool closing_ = false;
    std::thread worker_;
};

} // namespace infinity::core::games
