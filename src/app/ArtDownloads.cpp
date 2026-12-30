#include "app/ArtDownloads.h"

#include <algorithm>

#include <SDL3/SDL.h>

#include "app/RemotePictures.h"
#include "core/games/Accent.h"
#include "core/games/SteamGridDb.h"

namespace infinity::app {

namespace {

constexpr size_t kMostAsMade = 24 * 1024 * 1024; // a background as its author made it, before it is made smaller

// The largest each kind is drawn.
struct Size {
    int across, down;
};
Size Most(const std::string &kind) {
    if (kind == "cover") return {600, 900};
    if (kind == "square") return {512, 512};
    if (kind == "logo") return {800, 400};
    return {1920, 1080};
}

std::string AsPng(SDL_Surface *surface) {
    std::string out;
    SDL_IOStream *io = SDL_IOFromDynamicMem();
    if (!io) return out;
    if (SDL_SavePNG_IO(surface, io, false)) {
        const Sint64 size = SDL_GetIOSize(io);
        const auto *bytes = static_cast<const char *>(SDL_GetPointerProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, nullptr));
        if (bytes && size > 0) out.assign(bytes, static_cast<size_t>(size));
    }
    SDL_CloseIO(io);
    return out;
}

} // namespace

std::string FitPicture(const std::string &bytes, int across, int down) {
    SDL_Surface *picture = DecodePicture(bytes, kMostAsMade);
    if (!picture) return {};
    const float w = static_cast<float>(picture->w), h = static_cast<float>(picture->h);
    float scale = std::min({1.0f, static_cast<float>(across) / w, static_cast<float>(down) / h});
    std::string out = scale < 1 || bytes.size() > kMaxPicture ? std::string() : bytes;
    for (int again = 0; out.empty() && again < 4; ++again, scale *= 0.75f) { // smaller until it is as light as the others too
        const int to_w = std::max(1, static_cast<int>(w * scale + 0.5f)), to_h = std::max(1, static_cast<int>(h * scale + 0.5f));
        while (picture && picture->w > 2 * to_w && picture->h > 2 * to_h) { // by halves: no pixel is left out
            SDL_Surface *half = SDL_ScaleSurface(picture, picture->w / 2, picture->h / 2, SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(picture);
            picture = half;
        }
        SDL_Surface *fit = picture ? SDL_ScaleSurface(picture, to_w, to_h, SDL_SCALEMODE_LINEAR) : nullptr;
        if (!fit) break;
        out = AsPng(fit);
        SDL_DestroySurface(fit);
        if (out.empty()) break;
        if (out.size() > kMaxPicture) out.clear();
    }
    SDL_DestroySurface(picture);
    return out;
}

ArtDownloads::~ArtDownloads() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void ArtDownloads::Ask(std::map<std::string, std::string> urls) {
    {
        std::lock_guard lock(mutex_);
        ++lot_seq_;
        done_.reset(), asked_.reset();
        if (urls.empty()) return;
        asked_ = std::move(urls);
    }
    wake_.notify_one();
}

std::optional<ui::IArtDownloads::Lot> ArtDownloads::Take() {
    std::lock_guard lock(mutex_);
    return std::exchange(done_, std::nullopt);
}

uint32_t ArtDownloads::Accent(const std::string &url) {
    if (!core::games::IsSteamGridDbPicture(url)) return 0;
    {
        std::lock_guard lock(mutex_);
        const auto [it, added] = accents_.try_emplace(url);
        if (!added) return it->second.value_or(0);
        accent_wanted_ = url;
    }
    wake_.notify_one();
    return 0;
}

void ArtDownloads::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stop_ || asked_ || !accent_wanted_.empty(); });
        if (stop_) return;
        if (!accent_wanted_.empty()) {
            const std::string url = std::exchange(accent_wanted_, {});
            lock.unlock();
            uint32_t accent = 0;
            if (SDL_Surface *picture = DecodePicture(FetchPicture(url, previews_, ".img"))) {
                accent = core::games::AccentOf(static_cast<const uint8_t *>(picture->pixels), picture->w, picture->h, picture->pitch);
                SDL_DestroySurface(picture);
            }
            lock.lock();
            accents_[url] = accent;
            continue;
        }
        const uint64_t seq = lot_seq_;
        const std::map<std::string, std::string> urls = *std::exchange(asked_, std::nullopt);
        lock.unlock();
        Lot lot;
        lot.whole = true;
        for (const auto &[kind, url] : urls) {
            const auto [across, down] = Most(kind);
            std::string bytes = core::games::IsSteamGridDbPicture(url) ? FitPicture(DownloadPicture(url, kMostAsMade), across, down) : std::string();
            if (bytes.empty()) lot.whole = false;
            else lot.bytes.emplace(kind, std::move(bytes));
            lock.lock();
            const bool wanted = !stop_ && seq == lot_seq_;
            lock.unlock();
            if (!wanted || !lot.whole) break;
        }
        lock.lock();
        if (seq == lot_seq_) done_ = std::move(lot);
    }
}

} // namespace infinity::app
