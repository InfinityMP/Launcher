#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include <SDL3/SDL.h>

#include "ui/nav/Pictures.h"

namespace infinity::app {

// Discord's avatar URL as a PNG of `size` pixels ("" when it is not Discord's CDN): what is fetched and kept.
std::string DiscordAvatarPng(const std::string &url, int size);
// A preview picture's URL when it is GameBanana's image host's ("" otherwise).
std::string GameBananaPicture(const std::string &url);

constexpr size_t kMaxPicture = 4 * 1024 * 1024; // an avatar, a preview or a game's art is no larger
// A picture from the network; "" none came, or it is larger than most.
std::string DownloadPicture(const std::string &url, size_t most = kMaxPicture);
// A picture from the disk when it was fetched before (dir, by its address), else from the network, and then kept; "" none.
std::string FetchPicture(const std::string &url, const std::filesystem::path &dir, const char *extension);
// A JPEG or PNG no larger than the launcher shows; null: it is not one. The caller's to destroy.
SDL_Surface *DecodePicture(std::string_view bytes, size_t most = kMaxPicture);

// The avatars and the mods' preview pictures, fetched by a thread of their own and kept on disk (by their address: a
// new picture has a new one), made into textures on the window's thread when a page asks for them. The previews not
// asked for in a while give their texture back once there are many.
class RemotePictures final : public ui::IRemotePictures {
  public:
    RemotePictures(SDL_Renderer *renderer, std::filesystem::path avatars_dir, std::filesystem::path previews_dir);
    ~RemotePictures() override;
    RemotePictures(const RemotePictures &) = delete;
    RemotePictures &operator=(const RemotePictures &) = delete;

    ui::Picture Avatar(const std::string &url) override;
    ui::Picture Preview(const std::string &url) override;
    void LetPreviewsGo() override;

  private:
    struct Item {
        enum State { Queued, Fetched, Ready, Failed } state = Queued;
        bool preview = false;
        std::string bytes; // Fetched: the file
        ui::Picture picture;
        uint64_t used = 0; // when a page last asked for it (ms)
    };
    ui::Picture Get(const std::string &url, bool preview);
    void Forget(size_t keep, uint64_t idle_ms); // with the lock: the previews over keep that were not shown for that long
    void Work();

    SDL_Renderer *renderer_;
    std::filesystem::path avatars_dir_, previews_dir_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::string> queue_;
    std::map<std::string, Item> items_; // by the address fetched
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::app
