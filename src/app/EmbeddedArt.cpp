#include "app/EmbeddedArt.h"

#include "app/EmbeddedData.h"
#include "core/log/Log.h"

namespace infinity::app {

namespace log = core::log;

EmbeddedGameArt::~EmbeddedGameArt() {
    for (auto &[key, picture] : cache_)
        if (picture.id) SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(static_cast<intptr_t>(picture.id)));
}

ui::Picture EmbeddedGameArt::Get(std::string_view game_id, ui::ArtKind kind) {
    const char *name = kind == ui::ArtKind::Square ? "square" : kind == ui::ArtKind::Hero ? "hero" : "logo";
    std::string key = std::string(game_id) + "/" + name;
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;

    ui::Picture picture;
    const GameArt art = kind == ui::ArtKind::Square ? GameArt::Square : kind == ui::ArtKind::Hero ? GameArt::Hero : GameArt::Logo;
    const auto bytes = EmbeddedArt(game_id, art);
    if (!bytes.empty() && renderer_) {
        SDL_IOStream *io = SDL_IOFromConstMem(bytes.data(), bytes.size());
        SDL_Surface *surface = io ? SDL_LoadPNG_IO(io, true) : nullptr;
        if (surface) {
            if (SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer_, surface)) {
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                picture.id = static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture));
                picture.w = static_cast<float>(surface->w);
                picture.h = static_cast<float>(surface->h);
            }
            SDL_DestroySurface(surface);
        }
        if (!picture.id) log::Warning("art: {} not loaded: {}", key, SDL_GetError());
    }
    cache_.emplace(std::move(key), picture);
    return picture;
}

} // namespace infinity::app
