#pragma once

#include <map>
#include <span>
#include <string>

#include <SDL3/SDL.h>

#include "ui/pages/GamePages.h"

namespace infinity::app {

// The art built into the launcher, made into textures the first time a page asks for it.
class EmbeddedGameArt final : public ui::IGameArt, public ui::IBrandArt {
  public:
    explicit EmbeddedGameArt(SDL_Renderer *renderer) : renderer_(renderer) {}
    ~EmbeddedGameArt() override;
    EmbeddedGameArt(const EmbeddedGameArt &) = delete;
    EmbeddedGameArt &operator=(const EmbeddedGameArt &) = delete;

    ui::Picture Get(std::string_view game_id, ui::ArtKind kind) override;
    ui::Picture Logo() override;
    ui::Picture Backdrop() override;

  private:
    ui::Picture Load(std::string key, std::span<const unsigned char> bytes);
    SDL_Renderer *renderer_;
    std::map<std::string, ui::Picture, std::less<>> cache_; // "<id>/<kind>"; an empty Picture: none, not tried again
};

} // namespace infinity::app
