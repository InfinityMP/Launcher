#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "core/games/GameAccount.h"
#include "core/games/GameCommands.h"
#include "core/system/Process.h"

namespace infinity::core::games {

// How a launch adapter's start reports while it gets ready (on the play thread).
struct AdapterProgress {
    std::function<void(int position)> in_line; // waiting for a seat: the place in line (0: being seated)
    const std::atomic<bool> &cancelled;        // the player stopped waiting
};

// Where a game can play besides Infinity's servers: a card of its own among them.
struct PlayPlace {
    std::string id;      // what PlayAt takes
    std::string service; // "OpenSmash"; "": on no server, offline
    bool on = false;     // the game's settings have it there
};

// A start that is offline although the player's settings say online: the service it would play on, and why it does not.
struct OfflineStart {
    std::string service; // "Infinity"
    enum class Why { SignedOut, NoAnswer } why = Why::SignedOut;
};

// What a launch adapter starts, and what it holds until the start is through.
struct AdapterStart {
    system::ProcessSpec spec;
    // Each line the program prints: true once it says the start went through (what was held is its own then). Empty: the
    // start is through once the program runs (then nothing need be captured).
    std::function<bool(const std::string &line)> started;
    // The program ended before that: what was taken for it goes back.
    std::function<void()> abandon;
    std::optional<OfflineStart> offline; // the player is told
};

// A recomp's additional setup for Play: how the launcher starts its game straight into online play when the recomp's
// own launcher does that only from its window. Pre-shipped in the launcher (the list of games is the launcher's),
// named by a game's infinity.json "launch_adapter". Every adapter credits the project whose behaviour it replicates.
class ILaunchAdapter {
  public:
    virtual ~ILaunchAdapter() = default;
    // Blocking, right before each start of the game itself (not of the recomp's own front end), through the adapter or not:
    // what the recomp's own launcher does to the install then. A failure is logged; the game starts all the same.
    virtual void BeforeStart(const InstallFacts & /*facts*/) {}
    // Whether this start goes through the adapter (online, signed in, the install able to); false: the manifest's
    // start, with why set for the log.
    virtual bool Applies(const InstallFacts &facts, const LaunchContext &context, std::string *why) const = 0;
    // Blocking: gets the start ready (a seat, in line if need be). nullopt with error set when it cannot
    // ("CANCELLED" when the player stopped waiting).
    virtual std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context,
                                                const AdapterProgress &progress, std::string *error) = 0;
    // The account of another service the game can play online with; null: only the player's Infinity one.
    virtual IGameAccount *Account() { return nullptr; }
    // The player's settings have the game online on Infinity (else on another service, or not at all).
    virtual bool OnInfinity(const InstallFacts &) const { return true; }
    // The other places, as this version of the game has them; and going to one ("": back to Infinity's), which writes the game's
    // settings. false: they could not be written.
    virtual std::vector<PlayPlace> Places(const InstallFacts &) const { return {}; }
    virtual bool PlayAt(const InstallFacts &, const std::string & /*place*/) const { return true; }
};

// The launcher's adapters, by id.
class LaunchAdapters {
  public:
    void Add(std::string id, std::unique_ptr<ILaunchAdapter> adapter) { adapters_[std::move(id)] = std::move(adapter); }
    ILaunchAdapter *Find(std::string_view id) const {
        const auto it = adapters_.find(std::string(id));
        return it == adapters_.end() ? nullptr : it->second.get();
    }

  private:
    std::map<std::string, std::unique_ptr<ILaunchAdapter>> adapters_;
};

} // namespace infinity::core::games
