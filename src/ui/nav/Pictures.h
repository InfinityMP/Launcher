#pragma once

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
    // A mod's preview picture (GameBanana's image host only; anything else stays empty): a JPEG or a PNG.
    virtual Picture Preview(const std::string &url) = 0;
};

} // namespace infinity::ui
