#pragma once

// The player's OpenSmash account, for a game played on OpenSmash's own servers: the sign-in in the browser, the session and the
// lobby ticket, as OpenSmash.Core/Account.cs and OnlinePass.cs of OpenSmash-Ultimate do them
// (https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate at 29ecfcc5, GPL-3.0-or-later), on the accounts service its
// account_service.json names. The key in it is meant for clients: what it can do is the service's to decide.
//
// The session is a refresh token that changes each time it is used, kept in the system's protected store and never logged.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/games/GameAccount.h"
#include "core/shares/SecretStore.h"

namespace infinity::core::games {

// The network the install plays online on, as its config/online_network.txt says; Infinity without the file, or with a word that is
// none of these.
enum class SmashNetwork { Infinity, OpenSmash, Offline };
SmashNetwork SmashNetworkOf(const std::filesystem::path &install);

// The accounts service's answer to a POST: the HTTP status (0 no answer) and the body.
struct SmashAnswer {
    int status = 0;
    std::string body;
};
// path: on the service ("/auth/v1/..."); bearer: "" none.
using SmashAccountPost = std::function<SmashAnswer(const std::string &path, const std::string &bearer, const std::string &json)>;
SmashAnswer PostSmashAccount(const std::string &path, const std::string &bearer, const std::string &json);

// What the sign-in page's browser came back with: one of the two, or nothing (a request that is not the sign-in's).
struct SmashReturn {
    std::string refresh_token, error;
};
SmashReturn SmashReturnFrom(const std::string &request_line, const std::string &state);
// The service itself says the session is over; a network's own page, or a request it did not understand, does not.
bool SmashSessionEnded(const SmashAnswer &answer);

class OpenSmashAccount final : public IGameAccount {
  public:
    explicit OpenSmashAccount(std::unique_ptr<shares::ISecretStore> secrets, SmashAccountPost post = PostSmashAccount,
                              std::chrono::milliseconds patience = std::chrono::minutes(10));
    ~OpenSmashAccount() override;
    OpenSmashAccount(const OpenSmashAccount &) = delete;
    OpenSmashAccount &operator=(const OpenSmashAccount &) = delete;

    std::string Service() const override { return "OpenSmash"; }
    bool InUse(const InstallFacts &facts) const override { return SmashNetworkOf(facts.install) == SmashNetwork::OpenSmash; }
    GameAccountSnapshot Snapshot() const override;
    std::string SignIn(SignInPages pages) override;
    void CancelSignIn() override;
    void SignOut() override;
    std::string AccountPage() const override;

    // Blocking: a new ticket for OpenSmash's lobby; signed_out: there is no session to ask for one with.
    struct Ticket {
        std::string text; // "" none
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

    std::unique_ptr<shares::ISecretStore> secrets_;
    SmashAccountPost post_;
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

// The launcher's own, its session kept in its data folder by the system's protected store.
std::unique_ptr<OpenSmashAccount> MakeOpenSmashAccount(const std::filesystem::path &data_dir);

} // namespace infinity::core::games
