#pragma once

#include <condition_variable>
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

// The avatars, fetched by a thread of their own and kept on disk (by their address: a new avatar has a new one), made
// into textures on the window's thread when a page asks for them.
class RemotePictures final : public ui::IRemotePictures {
  public:
    RemotePictures(SDL_Renderer *renderer, std::filesystem::path cache_dir);
    ~RemotePictures() override;
    RemotePictures(const RemotePictures &) = delete;
    RemotePictures &operator=(const RemotePictures &) = delete;

    ui::Picture Avatar(const std::string &url) override;

  private:
    struct Item {
        enum State { Queued, Fetched, Ready, Failed } state = Queued;
        std::string bytes; // Fetched: the PNG
        ui::Picture picture;
    };
    void Work();
    std::string Fetch(const std::string &url);

    SDL_Renderer *renderer_;
    std::filesystem::path cache_dir_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::string> queue_;
    std::map<std::string, Item> items_; // by the PNG's address
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::app
