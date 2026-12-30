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
// arguments, a colour and pictures the player chose. Each one is kept as a game of the library's is, in <data>/own/<id>, and is
// from then on a game like the others; what is of the network, or of a release, it has none of (InfinityProfile::own).
namespace infinity::core::games {

struct OwnGame {
    std::string id;                 // "own-ship-of-harkinian"; "" a new one's
    std::string name;
    std::filesystem::path folder;   // where the recomp is (the library's entry keeps it)
    std::filesystem::path program;  // what starts it
    std::vector<std::string> arguments;
    std::string accent;             // "#RRGGBB" ("" none)
};
// Its pictures, PNG or JPEG, by kind ("cover", "square", "hero", "logo"): those here take the place of what it had, "" none.
using OwnArt = std::map<std::string, std::string, std::less<>>;

// What the player types after a program: words, "several words" as one, \" a quote. And the same words as a line.
std::vector<std::string> SplitArguments(std::string_view line);
std::string JoinArguments(const std::vector<std::string> &arguments);
// "#RRGGBB" of what was typed ("8a6bff" too), upper case; "" when it is not a colour.
std::string ColourCode(std::string_view typed);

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
    // Those of ids that are kept here, among the library's.
    void AddTo(PackSet &packs, const std::vector<std::string> &ids) const;

  private:
    std::filesystem::path dir_;
};

} // namespace infinity::core::games
