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
    const char *name = "logo";
    switch (kind) {
    case ui::ArtKind::Square: name = "square"; break;
    case ui::ArtKind::Hero: name = "hero"; break;
    case ui::ArtKind::Logo: break;
    case ui::ArtKind::Cover: name = "cover"; break;
    }
    const std::string_view png = packs_.Art(game_id, name);
    return Load(std::string(game_id) + "/" + name, {reinterpret_cast<const unsigned char *>(png.data()), png.size()});
}
ui::Picture EmbeddedGameArt::Logo() { return Load("infinity/logo", EmbeddedBrandLogo()); }

ui::Picture EmbeddedGameArt::Backdrop() { return Load("infinity/backdrop", EmbeddedBrandBackdrop()); }

ui::Picture EmbeddedGameArt::Load(std::string key, std::span<const unsigned char> bytes) {
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;
    ui::Picture picture;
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
