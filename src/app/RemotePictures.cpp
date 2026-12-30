#include "app/RemotePictures.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

#include "core/games/SteamGridDb.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"
#include "core/system/Sha256.h"

// stb_image's JPEG and PNG decoders (third_party/stb), for the mods' preview pictures, as mkw-recomp builds it
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

namespace infinity::app {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

constexpr int kMaxSide = 4096;                 // a picture larger than this is not decoded
constexpr size_t kKeptPreviews = 96;           // textures kept while not shown
constexpr uint64_t kIdleMs = 60'000;           // not shown for this long: its texture may go
constexpr size_t kCachedFiles = 600;           // the previews' folder keeps this many files

SDL_Texture *Texture(const ui::Picture &p) { return reinterpret_cast<SDL_Texture *>(static_cast<intptr_t>(p.id)); }

// The oldest files of the folder go once it holds more than `keep`.
void Prune(const fs::path &dir, size_t keep) {
    std::error_code ec;
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (const fs::directory_entry &e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file(ec)) files.emplace_back(e.last_write_time(ec), e.path());
    if (files.size() <= keep) return;
    std::sort(files.begin(), files.end());
    for (size_t i = 0; i + keep < files.size(); ++i) fs::remove(files[i].second, ec);
}

} // namespace

std::string DiscordAvatarPng(const std::string &url, int size) {
    static constexpr std::string_view kCdn = "https://cdn.discordapp.com/";
    if (!url.starts_with(kCdn)) return "";
    std::string path = url.substr(0, url.find_first_of("?#"));
    const size_t slash = path.rfind('/'), dot = path.rfind('.');
    if (dot != std::string::npos && dot > slash) path.resize(dot); // .webp, .gif, .jpg: Discord gives any as a PNG
    return path + ".png?size=" + std::to_string(size);
}

std::string GameBananaPicture(const std::string &url) {
    static constexpr std::string_view kHost = "https://images.gamebanana.com/";
    if (!url.starts_with(kHost) || url.find_first_of("?#@\\") != std::string::npos || url.find("..") != std::string::npos) return "";
    return url;
}

SDL_Surface *DecodePicture(std::string_view bytes, size_t most) {
    const auto *data = reinterpret_cast<const stbi_uc *>(bytes.data());
    const int size = static_cast<int>(bytes.size());
    int w = 0, h = 0, channels = 0;
    if (bytes.size() > most || !stbi_info_from_memory(data, size, &w, &h, &channels) || w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide) return nullptr;
    stbi_uc *pixels = stbi_load_from_memory(data, size, &w, &h, &channels, 4);
    if (!pixels) return nullptr;
    SDL_Surface *view = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, pixels, w * 4);
    SDL_Surface *out = view ? SDL_DuplicateSurface(view) : nullptr;
    SDL_DestroySurface(view);
    stbi_image_free(pixels);
    return out;
}

RemotePictures::RemotePictures(SDL_Renderer *renderer, fs::path avatars_dir, fs::path previews_dir)
    : renderer_(renderer), avatars_dir_(std::move(avatars_dir)), previews_dir_(std::move(previews_dir)), worker_([this] { Work(); }) {}

RemotePictures::~RemotePictures() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
    for (auto &[url, item] : items_)
        if (item.picture.id) SDL_DestroyTexture(Texture(item.picture));
}

ui::Picture RemotePictures::Avatar(const std::string &url) {
    const std::string png = DiscordAvatarPng(url, 128);
    return png.empty() ? ui::Picture() : Get(png, false);
}

ui::Picture RemotePictures::Preview(const std::string &url) {
    const std::string picture = core::games::IsSteamGridDbPicture(url) ? url : GameBananaPicture(url);
    return picture.empty() ? ui::Picture() : Get(picture, true);
}

ui::Picture RemotePictures::Get(const std::string &url, bool preview) {
    std::unique_lock lock(mutex_);
    auto [it, added] = items_.try_emplace(url);
    Item &item = it->second;
    item.used = SDL_GetTicks();
    if (added) {
        item.preview = preview;
        queue_.push_back(url);
        Forget(kKeptPreviews, kIdleMs);
        lock.unlock();
        wake_.notify_one();
        return {};
    }
    if (item.state != Item::Fetched) return item.picture;
    // the texture is the renderer's: made here, on the window's thread
    SDL_Surface *surface = nullptr;
    if (item.preview) {
        surface = DecodePicture(item.bytes);
    } else if (SDL_IOStream *io = SDL_IOFromConstMem(item.bytes.data(), item.bytes.size())) {
        surface = SDL_LoadPNG_IO(io, true);
    }
    if (surface) {
        if (SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer_, surface)) {
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            item.picture = {static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)), static_cast<float>(surface->w), static_cast<float>(surface->h)};
        }
        SDL_DestroySurface(surface);
    }
    item.state = item.picture ? Item::Ready : Item::Failed;
    if (!item.picture) log::Warning("picture: not one ({})", item.preview ? stbi_failure_reason() : SDL_GetError());
    item.bytes.clear();
    item.bytes.shrink_to_fit();
    return item.picture;
}

// Many previews made: the ones not shown for a while are let go (asked for again, they come from the disk).
void RemotePictures::LetPreviewsGo() {
    std::lock_guard lock(mutex_);
    Forget(0, 0);
}

void RemotePictures::Forget(size_t keep, uint64_t idle_ms) {
    size_t previews = 0;
    for (const auto &[url, item] : items_) previews += item.preview ? 1 : 0;
    if (previews <= keep) return;
    const uint64_t now = SDL_GetTicks();
    for (auto it = items_.begin(); it != items_.end() && previews > keep;) {
        Item &item = it->second;
        if (item.preview && (item.state == Item::Ready || item.state == Item::Failed) && now - item.used >= idle_ms) {
            if (item.picture.id) SDL_DestroyTexture(Texture(item.picture));
            it = items_.erase(it);
            --previews;
        } else {
            ++it;
        }
    }
}

void RemotePictures::Work() {
    for (;;) {
        std::string url;
        bool preview = false;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            url = std::move(queue_.front());
            queue_.pop_front();
            const auto it = items_.find(url);
            if (it == items_.end()) continue;
            preview = it->second.preview;
        }
        std::string bytes = FetchPicture(url, preview ? previews_dir_ : avatars_dir_, preview ? ".img" : ".png");
        if (preview) Prune(previews_dir_, kCachedFiles);
        std::lock_guard lock(mutex_);
        const auto it = items_.find(url);
        if (it == items_.end()) continue;
        it->second.state = bytes.empty() ? Item::Failed : Item::Fetched;
        it->second.bytes = std::move(bytes);
    }
}

std::string FetchPicture(const std::string &url, const fs::path &dir, const char *extension) {
    core::system::Sha256 sha;
    sha.Update(url.data(), url.size());
    const fs::path file = dir / (sha.FinalHex() + extension);
    {
        std::ifstream in(file, std::ios::binary);
        if (in) {
            std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (!bytes.empty()) return bytes;
        }
    }
    const std::string bytes = DownloadPicture(url);
    if (bytes.empty()) return bytes;
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream(file, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

std::string DownloadPicture(const std::string &url, size_t most) {
    std::string bytes;
    int status = 0;
    core::system::HttpStreamHandlers handlers;
    handlers.allow_http = url.starts_with("http://"); // a test server's: every other address here is one the launcher made, of https
    handlers.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= most;
    };
    handlers.on_data = [&](const char *data, size_t size) {
        if (bytes.size() + size > most) return false;
        bytes.append(data, size);
        return true;
    };
    const auto result = core::system::HttpGetStream(url, 0, handlers);
    if (status != 200 || result.aborted || bytes.empty()) {
        log::Warning("picture: {} not fetched ({} {})", url, status, result.error);
        return "";
    }
    return bytes;
}

} // namespace infinity::app
