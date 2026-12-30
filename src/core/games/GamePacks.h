#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/i18n/GameTexts.h"

// The game library's data: a folder with library.json (the games, in the order Home's Add a game lists them) and each
// game's own (<id>/recomplauncher.json, infinity.json, art/*.png, i18n/*.lang). The launcher's games are the apps Infinity lists
// (LiveLibrary.h), put into one of these; --library gives it a folder of the developer's under them. InfinityMP/GameLibrary
// publishes one for the launchers up to 0.1.x, which had theirs from it.
namespace infinity::core::games {

// One game's files.
struct GamePack {
    std::string id;
    GameFiles files;
    std::map<std::string, std::string_view, std::less<>> texts; // by language ("pt-BR")
    std::map<std::string, std::string_view, std::less<>> art;   // PNG or JPEG bytes by kind: "square", "hero", "logo", "cover"
};

// library.json: the games, by id (the published one has an object for each, with its "id").
struct PackIndex {
    int64_t revision = 0; // raised by each publication
    std::vector<std::string> games;
};
std::optional<PackIndex> ParsePackIndex(std::string_view json, std::string *error);
// A name that is safe as the game's folder: lower-case letters, digits, '-' and '_'.
bool ValidPackId(std::string_view id);

// The games the launcher runs with. It owns the bytes of those read from a folder; everything taken from it lives as
// long as it does.
class PackSet {
  public:
    PackSet() = default;
    PackSet(int64_t revision, std::vector<GamePack> games) : revision_(revision), games_(std::move(games)) {}
    PackSet(PackSet &&) = default;
    PackSet &operator=(PackSet &&) = default;
    PackSet(const PackSet &) = delete;
    PackSet &operator=(const PackSet &) = delete;

    int64_t Revision() const { return revision_; }
    const std::vector<GamePack> &Games() const { return games_; }
    const GamePack *Find(std::string_view id) const;
    std::vector<GameFiles> Files() const;
    std::vector<i18n::GameTextFile> Texts() const;
    std::string_view Art(std::string_view id, std::string_view kind) const; // empty: none

    // Adds <folder>/<id> read from the disk; false when its files are not there or do not parse (nothing is added).
    // change: what is made of recomplauncher.json and infinity.json before they are taken.
    using Change = std::function<void(std::string &manifest, std::string &infinity)>;
    bool Read(const std::filesystem::path &folder, const std::string &id, std::string *error, const Change &change = {});
    void Add(GamePack pack) { games_.push_back(std::move(pack)); }
    void SetRevision(int64_t revision) { revision_ = revision; }
    // Bytes for a pack to point at, kept as long as this.
    std::string_view Keep(std::string bytes) { return storage_.emplace_back(std::move(bytes)); }

  private:
    int64_t revision_ = 0;
    std::vector<GamePack> games_;
    std::deque<std::string> storage_; // a deque: what is in it never moves
};

// A library's folder read whole (a developer's, --library and --check-library): each game left out is in errors.
PackSet ReadPackFolder(const std::filesystem::path &folder, std::vector<std::string> *errors);

} // namespace infinity::core::games
