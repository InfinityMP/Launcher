#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/settings/Settings.h"

namespace infinity::core::games {

// The games that came with a newer game library: each is announced to the player once, and marked as new where games
// are added for a while after.
class INewGames {
  public:
    virtual ~INewGames() = default;
    // Those the player was not told about yet, in the library's order.
    virtual std::vector<std::string> ToAnnounce() const = 0;
    // The player was told about this one: not again, in any run.
    virtual void Announced(std::string_view id) = 0;
    // Not announced yet, or announced in the last kNewFor seconds.
    virtual bool IsNew(std::string_view id) const = 0;
};

// Kept in the launcher's settings: "games_known", the ids the player knows of, and "games_new", the ones announced
// lately ("ssbu=<when, in seconds>"). The games of the first start are all known: only what comes later is new. What is
// not answered before the launcher closes is announced at the next start.
class NewGames final : public INewGames {
  public:
    static constexpr int64_t kNewFor = 14 * 24 * 3600;

    // games: the ids of the games offered in this run, in order; now: seconds since 1970.
    // quiet: those of them that are marked as new and not announced, the community mods.
    NewGames(settings::ISettings &settings, std::vector<std::string> games, int64_t now, const std::vector<std::string> &quiet = {});

    std::vector<std::string> ToAnnounce() const override { return waiting_; }
    void Announced(std::string_view id) override;
    bool IsNew(std::string_view id) const override;

  private:
    void Keep();

    settings::ISettings &settings_;
    int64_t now_;
    std::vector<std::string> known_, waiting_;
    struct Fresh {
        std::string id;
        int64_t since = 0;
    };
    std::vector<Fresh> fresh_;
};

} // namespace infinity::core::games
