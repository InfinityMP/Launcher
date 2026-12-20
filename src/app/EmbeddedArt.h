#pragma once

#include <map>
#include <span>
#include <string>

#include <SDL3/SDL.h>

#include "core/games/GamePacks.h"
#include "ui/pages/GamePages.h"

namespace infinity::app {

// The games' art (the game library's) and the launcher's own (built in), made into textures the first time a page asks for it.
class EmbeddedGameArt final : public ui::IGameArt, public ui::IBrandArt {
  public:
    EmbeddedGameArt(SDL_Renderer *renderer, const core::games::PackSet &packs) : renderer_(renderer), packs_(&packs) {}
    ~EmbeddedGameArt() override;
    EmbeddedGameArt(const EmbeddedGameArt &) = delete;
    EmbeddedGameArt &operator=(const EmbeddedGameArt &) = delete;

    ui::Picture Get(std::string_view game_id, ui::ArtKind kind) override;
    ui::Picture Logo() override;
    ui::Picture Backdrop() override;
    // Another game library's art: the textures made so far go (no page may hold one).
    void Use(const core::games::PackSet &packs);

  private:
    ui::Picture Load(std::string key, std::span<const unsigned char> bytes, bool blurred = false);
    SDL_Renderer *renderer_;
    const core::games::PackSet *packs_;
    std::map<std::string, ui::Picture, std::less<>> cache_; // "<id>/<kind>"; an empty Picture: none, not tried again
};

} // namespace infinity::app
