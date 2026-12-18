#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace infinity::core::platform {

// A variable of the environment, nullopt when it is not set.
using EnvLookup = std::function<std::optional<std::string>(const char *name)>;

// How Steam started the launcher, from the variables it sets (mkw-recomp's cfg.c, MKWMP's DesktopEnvironment.cs).
struct SteamSession {
    bool started_by_steam = false; // SteamGameId or SteamAppId: Steam started it (a non-Steam shortcut too)
    bool gamepad_ui = false;       // Big Picture or Game Mode: SteamGamepadUI=1 (SteamTenfoot=1 before 2023)
    bool gamescope = false;        // inside gamescope, Game Mode's compositor: GAMESCOPE_WAYLAND_DISPLAY, or
                                   // XDG_CURRENT_DESKTOP=gamescope
    bool steam_deck = false;       // SteamDeck=1, which Steam sets on the Deck

    // Steam's gamepad UI is in front: the desktop's browser would open behind it, or nowhere.
    bool Console() const { return gamepad_ui || gamescope; }
    // A desktop with a file manager to show a folder in: none in Game Mode.
    bool HasFileManager() const { return !gamescope; }
};

SteamSession ReadSteamSession(const EnvLookup &env);
SteamSession CurrentSteamSession();
// The process's own environment, as EnvLookup.
std::optional<std::string> CurrentEnv(const char *name);

// The address to hand the desktop: under Steam's gamepad UI a web page opens in Steam's own browser
// (steam://openurl/<address>, as mkw-recomp's plugins do); anything else as it is.
std::string DesktopAddress(const std::string &address, const SteamSession &session);

// "x11" when the launcher's window should go through XWayland, else "". Steam (an X11 client) cannot see a native
// Wayland window take the focus: from Big Picture on a Wayland desktop (KDE Plasma, Bazzite) the controller kept
// driving Steam's own layout and none of its buttons reached the game (mkw-recomp cfg.h cfg_steam_video_driver).
// Only when Steam started it, both displays are there, outside gamescope (X11 already), and neither SDL_VIDEO_DRIVER
// (SDL_VIDEODRIVER) nor INFINITY_STEAM_X11=0 says otherwise.
std::string SteamVideoDriver(const EnvLookup &env);

// The Steam Deck's board (/sys/class/dmi/id): Valve's, product Jupiter (LCD) or Galileo (OLED).
bool SteamDeckBoard(std::string_view vendor, std::string_view product);

} // namespace infinity::core::platform
