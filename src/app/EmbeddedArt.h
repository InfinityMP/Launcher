#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>

#include <SDL3/SDL.h>

#include "core/games/GamePacks.h"
#include "ui/pages/GamePages.h"

namespace infinity::app {

// The pictures of the games the library has none of, by a thread of its own: the network's (of SteamGridDB), kept on the disk.
class ArtFetcher {
  public:
    explicit ArtFetcher(std::filesystem::path dir) : dir_(std::move(dir)), worker_([this] { Work(); }) {}
    ~ArtFetcher();
    ArtFetcher(const ArtFetcher &) = delete;
    ArtFetcher &operator=(const ArtFetcher &) = delete;
    // The picture's bytes ("" there is none), once; nothing while it is on its way.
    std::optional<std::string> Take(const std::string &url);

  private:
    void Work();
    std::filesystem::path dir_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::string> queue_;
    std::map<std::string, std::optional<std::string>> asked_;
    bool stop_ = false;
    std::thread worker_;
};

// The games' art (the game library's) and the launcher's own (built in), made into textures the first time a page asks for it.
class EmbeddedGameArt final : public ui::IGameArt, public ui::IBrandArt {
  public:
    using Numbers = std::map<std::string, uint64_t, std::less<>>; // by game id: its number on SteamGridDB
    // art_url: where the network's pictures are, "<art_url>/<number>/cover.jpg"; kept: the folder they stay in.
    EmbeddedGameArt(SDL_Renderer *renderer, const core::games::PackSet &packs, Numbers numbers, std::string art_url, std::filesystem::path kept)
        : renderer_(renderer), packs_(&packs), numbers_(std::move(numbers)), art_url_(std::move(art_url)), fetcher_(std::move(kept)) {}
    ~EmbeddedGameArt() override;
    EmbeddedGameArt(const EmbeddedGameArt &) = delete;
    EmbeddedGameArt &operator=(const EmbeddedGameArt &) = delete;

    ui::Picture Get(std::string_view game_id, ui::ArtKind kind) override;
    ui::Picture Logo() override;
    ui::Picture Backdrop() override;
    // Another game library's art: the textures made so far go (no page may hold one).
    void Use(const core::games::PackSet &packs, Numbers numbers);

  private:
    ui::Picture Load(std::string key, std::span<const unsigned char> bytes, bool blurred = false);
    // The game's own bytes of a kind, else the network's; nothing while those are on their way.
    ui::Picture Fetched(std::string key, uint64_t number, const std::string &file, bool blurred);
    ui::Picture Make(std::string key, SDL_Surface *surface, bool blurred);
    SDL_Renderer *renderer_;
    const core::games::PackSet *packs_;
    Numbers numbers_;
    std::string art_url_;
    ArtFetcher fetcher_;
    std::map<std::string, ui::Picture, std::less<>> cache_; // "<id>/<kind>"; an empty Picture: none, not tried again
};

} // namespace infinity::app
