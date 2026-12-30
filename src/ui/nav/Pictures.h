#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "ui/pages/GamePages.h"

namespace infinity::ui {

// Pictures from the network (a player's avatar): an empty Picture until it has come, then the same one every frame.
// Asked for on the window's thread, fetched off it.
class IRemotePictures {
  public:
    virtual ~IRemotePictures() = default;
    // A Discord avatar (its CDN only; anything else stays empty), at a size fit for a disc.
    virtual Picture Avatar(const std::string &url) = 0;
    // A mod's preview picture, or one of a game's (GameBanana's image host and SteamGridDB's only; anything else stays empty):
    // a JPEG or a PNG.
    virtual Picture Preview(const std::string &url) = 0;
    // The previews not drawn lately give their memory back now: the page with many of them closed.
    virtual void LetPreviewsGo() = 0;
};

// The pictures a player chose for a game of their own, brought to be kept with it. Off the window's thread, one lot at a time.
class IArtDownloads {
  public:
    virtual ~IArtDownloads() = default;
    struct Lot {
        bool whole = false;                       // every one came
        std::map<std::string, std::string> bytes; // by kind, PNG or JPEG, no larger than the launcher shows them
    };
    // By kind ("cover", "square", "hero", "logo"), from SteamGridDB only. The lot asked for before is forgotten; {}: only that.
    virtual void Ask(std::map<std::string, std::string> urls) = 0;
    // Once, when the lot has ended.
    virtual std::optional<Lot> Take() = 0;
    // The colour a picture lives by, 0xFFRRGGBB: 0 until it is known, and when it has none.
    virtual uint32_t Accent(const std::string &url) = 0;
};

} // namespace infinity::ui
