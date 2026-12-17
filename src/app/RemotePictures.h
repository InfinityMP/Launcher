#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <SDL3/SDL.h>

#include "ui/nav/Pictures.h"

namespace infinity::app {

// Discord's avatar URL as a PNG of `size` pixels ("" when it is not Discord's CDN): what is fetched and kept.
std::string DiscordAvatarPng(const std::string &url, int size);
// A preview picture's URL when it is GameBanana's image host's ("" otherwise).
std::string GameBananaPicture(const std::string &url);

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

  private:
    struct Item {
        enum State { Queued, Fetched, Ready, Failed } state = Queued;
        bool preview = false;
        std::string bytes; // Fetched: the file
        ui::Picture picture;
        uint64_t used = 0; // when a page last asked for it (ms)
    };
    ui::Picture Get(const std::string &url, bool preview);
    void Forget();
    void Work();
    std::string Fetch(const std::string &url, bool preview);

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
