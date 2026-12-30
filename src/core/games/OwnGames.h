#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/GamePacks.h"

// The player's own games: recomps that are not on Infinity's list, added from a folder of theirs with a name, a program, its
// arguments, a colour and pictures the player chose, and what the recomplauncher.json in that folder says. Each one is kept as a game of the library's is, in <data>/own/<id>, and is
// from then on a game like the others; what is of the network, or of a release, it has none of (InfinityProfile::own).
namespace infinity::core::games {

struct OwnGame {
    std::string id;                 // "own-ship-of-harkinian"; "" a new one's
    std::string name;
    std::filesystem::path folder;   // where the recomp is (the library's entry keeps it)
    std::filesystem::path program;  // what starts it
    std::vector<std::string> arguments;
    std::string accent;             // "#RRGGBB" ("" none)
    // As the recomplauncher.json in its folder says, besides the above: its settings, its setup, its saves, and started as Recomp
    // Launcher starts it. false: as the player starts it themselves, knowing of no launcher.
    bool guided = false;
};
// Its pictures, PNG or JPEG, by kind ("cover", "square", "hero", "logo"): those here take the place of what it had, "" none.
using OwnArt = std::map<std::string, std::string, std::less<>>;

// What the player types after a program: words, "several words" as one, \" a quote. And the same words as a line.
std::vector<std::string> SplitArguments(std::string_view line);
std::string JoinArguments(const std::vector<std::string> &arguments);
// "#RRGGBB" of what was typed ("8a6bff" too), upper case; "" when it is not a colour.
std::string ColourCode(std::string_view typed);

// What the recomp in that folder says of itself in its recomplauncher.json; none: it has none that can be read.
std::optional<RecompManifest> FolderManifest(const std::filesystem::path &folder);
// The program that manifest starts, there: the first of its candidates that is, or, while its setup has not made it yet, the
// first it names. Empty: it is not there and nothing makes it.
std::filesystem::path GuidedProgram(const RecompManifest &manifest, const std::filesystem::path &folder);

// The program of a recomp's folder when there is only one it can be; empty otherwise.
std::filesystem::path OnlyProgram(const std::filesystem::path &folder);

class OwnGames {
  public:
    explicit OwnGames(std::filesystem::path dir) : dir_(std::move(dir)) {}

    // An id for a new one of that name, that no game kept here has.
    std::string NewId(std::string_view name) const;
    bool Save(const OwnGame &game, const OwnArt &art) const;
    // As it was saved, its program in folder (where the game is now).
    std::optional<OwnGame> Read(const std::string &id, const std::filesystem::path &folder) const;
    void Remove(const std::string &id) const;
    // Those kept here of the games given (id, and the folder each one is in now), among the library's. A guided one is described by
    // its folder's manifest as it is now, with what the player chose over it.
    struct Placed {
        std::string id;
        std::filesystem::path folder;
    };
    void AddTo(PackSet &packs, const std::vector<Placed> &games) const;

  private:
    std::filesystem::path dir_;
};

} // namespace infinity::core::games
