#pragma once

// OpenSmash-Ultimate's (Super Smash Bros. Ultimate's recomp) part of its own launcher that the game does not do itself.
//
// The complete save is a port of OpenSmash.Core/CompleteSave.cs of OpenSmash-Ultimate v0.6.3
// (https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate, GPL-3.0-or-later; itself a port of SSBU Arena's): before the
// game starts, its save gets what the game gives along the way as already given and already shown. Where things are in the
// save, the masks and every reason to leave a save alone are that file's.

#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "core/games/LaunchAdapter.h"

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

// Online play through Infinity is not here yet: the game starts as its manifest says.
class OpenSmashStart final : public ILaunchAdapter {
  public:
    void BeforeStart(const InstallFacts &facts) override;
    bool Applies(const InstallFacts &facts, const LaunchContext &context, std::string *why) const override;
    std::optional<AdapterStart> Prepare(const InstallFacts &facts, const LaunchContext &context, const AdapterProgress &progress,
                                        std::string *error) override;
};

} // namespace infinity::core::games
