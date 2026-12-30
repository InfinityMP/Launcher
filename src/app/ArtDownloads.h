#pragma once

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "ui/nav/Pictures.h"

namespace infinity::app {

// A picture as it is kept with a game: as it came when it is no larger than across x down, else made smaller (a PNG). "": it is no
// picture.
std::string FitPicture(const std::string &bytes, int across, int down);

class ArtDownloads final : public ui::IArtDownloads {
  public:
    // previews: the folder RemotePictures keeps its previews in, whose colours are asked for.
    explicit ArtDownloads(std::filesystem::path previews) : previews_(std::move(previews)), worker_([this] { Work(); }) {}
    ~ArtDownloads() override;
    ArtDownloads(const ArtDownloads &) = delete;
    ArtDownloads &operator=(const ArtDownloads &) = delete;

    void Ask(std::map<std::string, std::string> urls) override;
    std::optional<Lot> Take() override;
    uint32_t Accent(const std::string &url) override;

  private:
    void Work();
    const std::filesystem::path previews_;
    std::mutex mutex_;
    std::condition_variable wake_;
    uint64_t lot_seq_ = 0;
    std::optional<std::map<std::string, std::string>> asked_; // not begun
    std::optional<Lot> done_;
    std::map<std::string, std::optional<uint32_t>> accents_;  // by address (nullopt: not looked at yet)
    std::string accent_wanted_;                               // the last one asked about
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::app
