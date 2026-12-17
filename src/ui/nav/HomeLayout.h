#pragma once

namespace infinity::ui {

// How Home lays out the games: big screen (a row of tiles, for a controller) or desktop (a grid of box art).
class IHomeLayout {
  public:
    virtual ~IHomeLayout() = default;
    virtual bool Desktop() const = 0;
    // false where only big screen makes sense (a SteamOS handheld): the switch is not offered
    virtual bool Switchable() const = 0;
    // To the other layout, kept for the next start.
    virtual void Switch() = 0;
};

} // namespace infinity::ui
