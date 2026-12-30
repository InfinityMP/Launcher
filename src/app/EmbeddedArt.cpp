#include "app/EmbeddedArt.h"

#include <algorithm>
#include <vector>

#include "app/EmbeddedData.h"
#include "app/RemotePictures.h"
#include "core/log/Log.h"

namespace infinity::app {

namespace log = core::log;

namespace {

// A small copy of a picture, blurred: drawn large, the shapes are gone and the colours stay. null when SDL could not
// make it.
SDL_Surface *Blurred(SDL_Surface *picture) {
    constexpr int kWidth = 96, kRadius = 3, kPasses = 3; // three box blurs are as good as a Gaussian
    constexpr float kVivid = 1.3f;                        // what the mixing takes from the colours, given back
    SDL_Surface *full = SDL_ConvertSurface(picture, SDL_PIXELFORMAT_RGBA32);
    if (!full) return nullptr;
    const int w = std::min(kWidth, full->w), h = std::max(1, full->h * w / std::max(1, full->w));
    SDL_Surface *out = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (out) {
        std::vector<float> from(static_cast<size_t>(w * h * 3)), to(from.size());
        const auto at = [w](int x, int y, int c) { return static_cast<size_t>((y * w + x) * 3 + c); };
        const auto *pixels = static_cast<const unsigned char *>(full->pixels);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) { // the mean of the pixels each one stands for
                const int x0 = x * full->w / w, x1 = std::max(x0 + 1, (x + 1) * full->w / w), y0 = y * full->h / h, y1 = std::max(y0 + 1, (y + 1) * full->h / h);
                for (int c = 0; c < 3; ++c) {
                    float sum = 0;
                    for (int sy = y0; sy < y1; ++sy)
                        for (int sx = x0; sx < x1; ++sx) sum += pixels[sy * full->pitch + sx * 4 + c];
                    from[at(x, y, c)] = sum / static_cast<float>((x1 - x0) * (y1 - y0));
                }
            }
        for (int pass = 0; pass < 2 * kPasses; ++pass) { // across, then down
            const int dx = pass % 2 ? 0 : 1, dy = 1 - dx;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (int c = 0; c < 3; ++c) {
                        float sum = 0;
                        for (int d = -kRadius; d <= kRadius; ++d) sum += from[at(std::clamp(x + d * dx, 0, w - 1), std::clamp(y + d * dy, 0, h - 1), c)];
                        to[at(x, y, c)] = sum / (2 * kRadius + 1);
                    }
            from.swap(to);
        }
        auto *written = static_cast<unsigned char *>(out->pixels);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                unsigned char *p = written + y * out->pitch + x * 4;
                const float grey = (from[at(x, y, 0)] + from[at(x, y, 1)] + from[at(x, y, 2)]) / 3;
                for (int c = 0; c < 3; ++c) p[c] = static_cast<unsigned char>(std::clamp(grey + (from[at(x, y, c)] - grey) * kVivid + 0.5f, 0.0f, 255.0f));
                p[3] = 255;
            }
    }
    SDL_DestroySurface(full);
    return out;
}

} // namespace

ArtFetcher::~ArtFetcher() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

std::optional<std::string> ArtFetcher::Take(const std::string &url) {
    {
        std::lock_guard lock(mutex_);
        const auto [it, added] = asked_.try_emplace(url);
        if (!added) {
            if (!it->second) return std::nullopt;
            std::optional<std::string> bytes = std::move(it->second);
            asked_.erase(it);
            return bytes;
        }
        queue_.push_back(url);
    }
    wake_.notify_one();
    return std::nullopt;
}

void ArtFetcher::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
        if (stop_) return;
        const std::string url = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        std::string bytes = FetchPicture(url.substr(0, url.find('#')), dir_, ".img");
        lock.lock();
        asked_[url] = std::move(bytes);
    }
}

EmbeddedGameArt::~EmbeddedGameArt() {
    for (auto &[key, picture] : cache_)
        if (picture.id) SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(static_cast<intptr_t>(picture.id)));
}

void EmbeddedGameArt::Use(const core::games::PackSet &packs, Numbers numbers) {
    for (auto it = cache_.begin(); it != cache_.end();) { // the launcher's own stays
        if (it->first.starts_with("infinity/")) {
            ++it;
            continue;
        }
        if (it->second.id) SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(static_cast<intptr_t>(it->second.id)));
        it = cache_.erase(it);
    }
    packs_ = &packs, numbers_ = std::move(numbers);
}

ui::Picture EmbeddedGameArt::Get(std::string_view game_id, ui::ArtKind kind) {
    const char *name = "logo";
    switch (kind) {
    case ui::ArtKind::Square: name = "square"; break;
    case ui::ArtKind::Hero: name = "hero"; break;
    case ui::ArtKind::Logo: break;
    case ui::ArtKind::Cover:
    case ui::ArtKind::Blurred: name = "cover"; break;
    }
    const bool blurred = kind == ui::ArtKind::Blurred;
    std::string_view png = packs_->Art(game_id, name);
    if (blurred && png.empty()) png = packs_->Art(game_id, "square");
    std::string key = std::string(game_id) + "/" + name + (blurred ? "/blurred" : "");
    if (png.empty())
        if (const auto number = numbers_.find(game_id); number != numbers_.end())
            return Fetched(std::move(key), number->second, std::string(name) + (kind == ui::ArtKind::Logo ? ".png" : ".jpg"), blurred);
    return Load(std::move(key), {reinterpret_cast<const unsigned char *>(png.data()), png.size()}, blurred);
}

ui::Picture EmbeddedGameArt::Fetched(std::string key, uint64_t number, const std::string &file, bool blurred) {
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;
    // the cover and the cover blurred are asked for each by itself, and are one file
    const auto bytes = fetcher_.Take(art_url_ + "/" + std::to_string(number) + "/" + file + (blurred ? "#blurred" : ""));
    if (!bytes) return {};
    if (bytes->empty()) return cache_.emplace(std::move(key), ui::Picture{}).first->second;
    return Make(std::move(key), DecodePicture(*bytes), blurred);
}
ui::Picture EmbeddedGameArt::Logo() { return Load("infinity/logo", EmbeddedBrandLogo()); }

ui::Picture EmbeddedGameArt::Backdrop() { return Load("infinity/backdrop", EmbeddedBrandBackdrop()); }

ui::Picture EmbeddedGameArt::Load(std::string key, std::span<const unsigned char> bytes, bool blurred) {
    if (const auto it = cache_.find(key); it != cache_.end()) return it->second;
    if (bytes.empty() || !renderer_) return cache_.emplace(std::move(key), ui::Picture{}).first->second;
    if (bytes[0] == 0xFF) return Make(std::move(key), DecodePicture({reinterpret_cast<const char *>(bytes.data()), bytes.size()}), blurred); // a JPEG
    SDL_IOStream *io = SDL_IOFromConstMem(bytes.data(), bytes.size());
    return Make(std::move(key), io ? SDL_LoadPNG_IO(io, true) : nullptr, blurred);
}

// The surface as a texture, and its own.
ui::Picture EmbeddedGameArt::Make(std::string key, SDL_Surface *surface, bool blurred) {
    ui::Picture picture;
    if (surface && blurred) {
        SDL_Surface *soft = Blurred(surface);
        SDL_DestroySurface(surface);
        surface = soft;
    }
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
    cache_.emplace(std::move(key), picture);
    return picture;
}
} // namespace infinity::app
