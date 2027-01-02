#pragma once

// MK8-online's "Play on Infinity", started from the launcher's Play.
//
// Replicates the behaviour of MK8-online (https://github.com/Vnnc1/MK8-online, branch fix-chore; GPL-3.0-or-later;
// its Infinity online by anarqz (InfinityMP) and contributors). Each piece names the file it follows:
// - apps/launcher/src/infinity/seat.rs: the seat (Seat::take), the game server's address (resolve, public) and the
//   ticket the runtime takes (usable_ticket);
// - apps/launcher/src/server.rs: which build plays (installation, candidate) and what refuses online (check_infinity);
// - crates/installer/src/{mii,ctgp,mii_native}.rs: the Mii profile, the CTGP preference, the converted Mii head;
// - apps/launcher/src/game_session.rs and crates/build-manager/src/supervisor.rs: the game supervisor's request
//   (`--game-supervisor`, one JSON line on its input, `READY <pid>` once the game runs), which keeps the seat while
//   the game plays (its Keeper) and sets the game up as MK8-online's own Play does;
// - apps/launcher/src/main.rs and installer_linux.rs: where its unpacked sources are (project_root).
// MK8-online's own launcher window never opens: the player's Infinity sign-in and server choice are the launcher's.

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "core/games/LaunchAdapter.h"
#include "core/games/PlayPreparation.h"
#include "core/online/Seats.h"

namespace infinity::core::games {

// What MK8-online keeps in its data folder that a start needs.
struct Mk8Data {
    std::string install_json; // active.json (a verified build) or candidate.json, as it is
    bool candidate = false;
    std::string mii_name;     // the Mii's name: the player's name in the game
    bool new_mii = false;     // there is no Mii yet: the start makes one with that name
    std::string refusal;      // why it can't play online ("" it can)
};
// Reads it from local (the --data-dir). Pure but for the files. gamertag: who a player without a Mii is ("": none is made).
Mk8Data ReadMk8Data(const std::filesystem::path &local, const std::string &gamertag = {});
// The player's first Mii, as MK8-online's own page makes it (mii.rs store: a new id, its default face), so the game
// starts online without asking for one; the player changes it in MK8-online. Never over one that is there.
bool WriteMk8Mii(const std::filesystem::path &local, const std::string &name);

// Where MK8-online unpacked this version's sources (its project_root), for the program at program; "" not found.
std::filesystem::path FindMk8Root(const std::filesystem::path &program);

// The game server's "host:port" as the runtime takes it: an IPv4 address, not on the player's own network unless
// the seat server is on this computer. nullopt when it is not one.
std::optional<std::string> Mk8GameServer(const std::string &lobby, bool local,
                                         const std::function<std::optional<std::string>(const std::string &host)> &ipv4);
// Whether the runtime takes the ticket.
bool Mk8TicketUsable(const std::string &ticket);

// The supervisor's request (one JSON line). player: the gamertag of the account that took the seat.
std::string Mk8SupervisorRequest(const std::filesystem::path &root, const std::filesystem::path &local, const Mk8Data &data,
                                 const std::string &language, const online::HeldSeat &seat, const std::string &player,
                                 const std::string &address, const std::string &host);

class Mk8OnlineStart final : public ILaunchAdapter {
  public:
    Mk8OnlineStart(IOnlineChoice &choice, online::SeatTaker &seats, std::function<std::string()> gamertag,
                   std::function<std::string()> language)
        : choice_(choice), seats_(seats), gamertag_(std::move(gamertag)), language_(std::move(language)) {}

    bool Applies(const InstallFacts &facts, const LaunchContext &context, std::string *why) const override;
    std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &progress,
                                        std::string *error) override;

  private:
    IOnlineChoice &choice_;
    online::SeatTaker &seats_;
    std::function<std::string()> gamertag_; // the player signed in ("" nobody)
    std::function<std::string()> language_;
};

} // namespace infinity::core::games
