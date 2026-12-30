#pragma once

#include <string>
#include <string_view>

#include "imgui.h"

namespace infinity::ui {

// A picture the GPU has: what the kit draws (Tile image, Ui::Image).
struct Picture {
    ImTextureID id = 0;
    float w = 0, h = 0;
    explicit operator bool() const { return id != 0; }
};

enum class ArtKind { Square, Hero, Logo, Cover, Blurred }; // Cover: the box art, portrait (2:3); Blurred: it, small and blurred, to fill a ground

// Each game's art, by game id. A game without art gets an empty Picture (its tile draws the generated art).
class IGameArt {
  public:
    virtual ~IGameArt() = default;
    virtual Picture Get(std::string_view game_id, ArtKind kind) = 0;
};

// The launcher's own art: the Infinity logo (on a transparent ground) and its backdrop (a dark neon network around
// the Infinity mark, cyan at the left and magenta at the right: a profile's band).
class IBrandArt {
  public:
    virtual ~IBrandArt() = default;
    virtual Picture Logo() = 0;
    virtual Picture Backdrop() = 0;
};

// The game the game pages show (Home picks it, the game page and its settings read it).
struct GameSelection {
    std::string game_id;
    std::string tab; // the game page's tab to open with ("lobbies", "board", "servers"; "" its first), or its settings' category, taken once
    std::string room; // the room or server (IsPlace) to start the game straight into as its page opens, taken once ("" none)
    std::string invitation; // the invitation (KeyOf) Home answers, taken once
    std::string add_game; // Add a game's card to open on, taken once ("" its first)
    bool add_now = false; // and how it is to be added is asked at once: its online mod was just chosen
    std::string own_game; // the player's own game its page changes ("" a new one is added)
    bool privacy_asked = false; // Play asked for the privacy policy already, this run
    std::string player; // the profile page's player, taken when it opens ("" the signed-in player); a player's stats page's too
    std::string stats_game; // that stats page's game: the portal's id ("mkwmp")
};

} // namespace infinity::ui
