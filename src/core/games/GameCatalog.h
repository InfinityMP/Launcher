#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

// "owner/name" against another, as GitHub compares them (case does not matter).
bool SameRepo(std::string_view a, std::string_view b);

// The games this launcher supports.
class IGameCatalog {
  public:
    virtual ~IGameCatalog() = default;
    virtual const std::vector<GameDescriptor> &All() const = 0;
    const GameDescriptor *Find(std::string_view id) const;
    // The game a recomp's repository is ("owner/name", any letter case), accepted or known; null when none.
    const GameDescriptor *FindByRepo(std::string_view repo) const;
};

// One game's two data files, as text.
struct GameFiles {
    std::string_view recomplauncher_json;
    std::string_view infinity_json;
};

// A catalog of the games built into the launcher. A file that does not parse is left out and logged: a broken game
// never stops the launcher.
class BuiltInCatalog final : public IGameCatalog {
  public:
    // Held: the games not out yet too (InfinityProfile::held), or only the ones players are offered.
    enum class Held { With, Without };
    explicit BuiltInCatalog(const std::vector<GameFiles> &files, Held held = Held::With);
    const std::vector<GameDescriptor> &All() const override { return games_; }
    const std::vector<std::string> &Errors() const { return errors_; }

  private:
    std::vector<GameDescriptor> games_;
    std::vector<std::string> errors_;
};

} // namespace infinity::core::games
