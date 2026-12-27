#pragma once

// OpenSmash-Ultimate's (Super Smash Bros. Ultimate's recomp) part of its own launcher that the game does not do itself.
//
// The complete save is a port of OpenSmash.Core/CompleteSave.cs of OpenSmash-Ultimate v0.6.3
// (https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate, GPL-3.0-or-later; itself a port of SSBU Arena's): before the
// game starts, its save gets what the game gives along the way as already given and already shown. Where things are in the
// save, the masks and every reason to leave a save alone are that file's.

//
// Online play on SmashMP (the Infinity server of InfinityMP/OpenSmashMP, played by the fork InfinityMP/OpenSmash-Ultimate):
// the game takes a lobby ticket from the file SSBU_ONLINE_TICKET_FILE names (its runtime/net_relay.c, read again at most
// every 5 s) and goes online to SSBU_OFFICIAL_LOBBY / SSBU_NET_RELAY. Which server that is comes from the Beholder's list, as
// for every other game: its address, and the port its lobby is on (meta.lobbyPort). The launcher gets the ticket from the server's
// POST /signin/v1/ticket with the player's identity token (OpenSmashMP rust/server: a ticket lasts 10 minutes) and
// writes a new one every 5 minutes while the game runs.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/games/LaunchAdapter.h"
#include "core/games/PlayPreparation.h"
#include "core/identity/Session.h"

namespace infinity::core::games {

// Why these bytes are not a save to change (a system_data.bin of the game's 13.0.5); "" they are one.
std::string SmashSaveProblem(const std::vector<uint8_t> &save);
// Everything: the base game's fighters, the Challenges board, the songs, the Mii outfits that are not add-ons, the movies
// and the help pages. Fighters: only them. Bits are only ever set, where missing; how many things changed (0: it had them all).
enum class SmashUnlock { Everything, Fighters };
int UnlockSmashSave(std::vector<uint8_t> &save, SmashUnlock what, const std::tm &now);

// The save of the install unlocked as its config/complete_save.txt and unlock_fighters.txt say (on unless "off"; OpenSmash's
// own window writes the same files), after a copy of it in save_backups. Only with the game closed. What was done, or why it
// was left alone; "" nothing to do (the game makes its save the first time it runs: the next start unlocks it).
std::string UnlockSmashInstall(const std::filesystem::path &install);

// The server the game plays on, as the identity token (its origin) and the game (its lobby, "host:port") name it.
struct SmashServer {
    std::string origin, lobby;
    bool operator==(const SmashServer &) const = default;
};
// It from what the Beholder's list says. nullopt: none known yet, it announces no lobby, its accounts are not those of the
// player's Identity Provider, or it is not on https (the player's token goes there; one on this computer may be on http).
std::optional<SmashServer> SmashServerFrom(const OnlineEndpoints &to);

// The ticket of the server's answer ({"ticket", "expires", "name"}) when the game takes it; nullopt not one.
std::optional<std::string> SmashTicketFrom(const std::string &body);
// The ticket written whole where the game reads it (a new file put in place of the old one, so a read never sees half).
bool WriteSmashTicket(const std::filesystem::path &file, const std::string &ticket);
// The game's start, made an online one on that server with the ticket in file.
void AddSmashOnline(system::ProcessSpec &spec, const SmashServer &server, const std::filesystem::path &file);
// Where the launcher keeps the install's ticket (beside the game's settings: never in the logs folder, which is shared).
std::filesystem::path SmashTicketFile(const std::filesystem::path &install);

// POST <origin>/signin/v1/ticket with the identity token: the HTTP status (0 no answer) and the body.
struct SmashAnswer {
    int status = 0;
    std::string body;
};
using SmashTicketPost = std::function<SmashAnswer(const std::string &origin, const std::string &token)>;
SmashAnswer PostSmashTicket(const std::string &origin, const std::string &token);

// Signed in and online: the game starts on SmashMP with a ticket, kept fresh while it runs. Not signed in, no server
// listed, or no ticket (the server out of reach): it starts as its manifest says, offline, and nothing is shown.
class OpenSmashStart final : public ILaunchAdapter {
  public:
    OpenSmashStart(IOnlineChoice &choice, identity::IIdentityTokens &tokens, std::function<std::string()> player, SmashTicketPost post = PostSmashTicket,
                   std::chrono::milliseconds renew = std::chrono::minutes(5), std::chrono::milliseconds retry = std::chrono::seconds(30),
                   std::chrono::milliseconds look = std::chrono::seconds(5))
        : choice_(choice), tokens_(tokens), player_(std::move(player)), post_(std::move(post)), renew_(renew), retry_(retry), look_(look) {}
    // While a game it started still runs, waits for it to end, renewing its ticket (the launcher's process ends then).
    ~OpenSmashStart() override;
    OpenSmashStart(const OpenSmashStart &) = delete;
    OpenSmashStart &operator=(const OpenSmashStart &) = delete;

    void BeforeStart(const InstallFacts &facts) override;
    bool Applies(const InstallFacts &facts, const LaunchContext &context, std::string *why) const override;
    std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &progress,
                                        std::string *error) override;

    // A fresh ticket from the server; nullopt none (not signed in, out of reach, refused). With cancelled: a player signed
    // in whose session token has not come yet (the launcher just started) is waited for, up to 10 s.
    std::optional<std::string> Ticket(const std::string &origin, const std::atomic<bool> *cancelled = nullptr);
    // Writes a new ticket to file every renew while running() says the game runs (retry after a failure). Once the
    // launcher is closing, running() is asked every look, so it ends soon after the game does.
    void KeepFresh(std::string origin, std::filesystem::path file, std::function<bool()> running);
    // The launcher closes: returns once the renewer of a game still playing has seen it end.
    void Close();

  private:
    IOnlineChoice &choice_;
    identity::IIdentityTokens &tokens_;
    std::function<std::string()> player_; // the player signed in ("" nobody)
    SmashTicketPost post_;
    std::chrono::milliseconds renew_, retry_, look_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool closing_ = false;    // the launcher is closing: the renewer goes on while the game runs, then ends
    uint64_t generation_ = 0; // a new start's renewer replaces the one before
    std::thread renewer_;
};

} // namespace infinity::core::games
