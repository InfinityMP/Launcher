#include "app/RemotePictures.h"

#include <fstream>
#include <iterator>
#include <system_error>

#include "core/log/Log.h"
#include "core/system/HttpStream.h"
#include "core/system/Sha256.h"

namespace infinity::app {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

constexpr size_t kMaxBytes = 4 * 1024 * 1024; // an avatar is far less; a larger answer is not one

} // namespace

std::string DiscordAvatarPng(const std::string &url, int size) {
    static constexpr std::string_view kCdn = "https://cdn.discordapp.com/";
    if (!url.starts_with(kCdn)) return "";
    std::string path = url.substr(0, url.find_first_of("?#"));
    const size_t slash = path.rfind('/'), dot = path.rfind('.');
    if (dot != std::string::npos && dot > slash) path.resize(dot); // .webp, .gif, .jpg: Discord gives any as a PNG
    return path + ".png?size=" + std::to_string(size);
}

RemotePictures::RemotePictures(SDL_Renderer *renderer, fs::path cache_dir)
    : renderer_(renderer), cache_dir_(std::move(cache_dir)), worker_([this] { Work(); }) {}

RemotePictures::~RemotePictures() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
    for (auto &[url, item] : items_)
        if (item.picture.id) SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(static_cast<intptr_t>(item.picture.id)));
}

ui::Picture RemotePictures::Avatar(const std::string &url) {
    const std::string png = DiscordAvatarPng(url, 128);
    if (png.empty()) return {};
    std::unique_lock lock(mutex_);
    auto [it, added] = items_.try_emplace(png);
    Item &item = it->second;
    if (added) {
        queue_.push_back(png);
        lock.unlock();
        wake_.notify_one();
        return {};
    }
    if (item.state != Item::Fetched) return item.picture;
    // the texture is the renderer's: made here, on the window's thread
    SDL_IOStream *io = SDL_IOFromConstMem(item.bytes.data(), item.bytes.size());
    SDL_Surface *surface = io ? SDL_LoadPNG_IO(io, true) : nullptr;
    if (surface) {
        if (SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer_, surface)) {
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            item.picture = {static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)), static_cast<float>(surface->w), static_cast<float>(surface->h)};
        }
        SDL_DestroySurface(surface);
    }
    item.state = item.picture ? Item::Ready : Item::Failed;
    if (!item.picture) log::Warning("avatar: not a picture: {}", SDL_GetError());
    item.bytes.clear();
    item.bytes.shrink_to_fit();
    return item.picture;
}

void RemotePictures::Work() {
    for (;;) {
        std::string url;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            url = std::move(queue_.front());
            queue_.pop_front();
        }
        std::string bytes = Fetch(url);
        std::lock_guard lock(mutex_);
        Item &item = items_[url];
        item.state = bytes.empty() ? Item::Failed : Item::Fetched;
        item.bytes = std::move(bytes);
    }
}

// From the disk when it was fetched before, else from the network (and then kept).
std::string RemotePictures::Fetch(const std::string &url) {
    core::system::Sha256 sha;
    sha.Update(url.data(), url.size());
    const fs::path file = cache_dir_ / (sha.FinalHex() + ".png");
    {
        std::ifstream in(file, std::ios::binary);
        if (in) {
            std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (!bytes.empty()) return bytes;
        }
    }
    std::string bytes;
    int status = 0;
    core::system::HttpStreamHandlers handlers;
    handlers.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= kMaxBytes;
    };
    handlers.on_data = [&](const char *data, size_t size) {
        if (bytes.size() + size > kMaxBytes) return false;
        bytes.append(data, size);
        return true;
    };
    const auto result = core::system::HttpGetStream(url, 0, handlers);
    if (status != 200 || result.aborted || bytes.empty()) {
        log::Warning("avatar: {} not fetched ({} {})", url, status, result.error);
        return "";
    }
    std::error_code ec;
    fs::create_directories(cache_dir_, ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

} // namespace infinity::app
