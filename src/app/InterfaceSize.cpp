#include "app/InterfaceSize.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include <SDL3/SDL.h>

namespace infinity::app {

namespace {

int Percent(const std::string &text) {
    const int v = std::atoi(text.c_str());
    return v >= 50 && v <= 200 ? v : 0;
}

// A Steam Deck or another handheld: Steam's Gaming Mode, SteamOS's flag, or a screen no larger than the Deck's.
bool Handheld() {
    for (const char *flag : {"SteamDeck", "GAMESCOPE_WAYLAND_DISPLAY"})
        if (const char *v = SDL_getenv(flag); v && *v && std::string(v) != "0") return true;
    if (const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
        const int w = std::max(mode->w, mode->h), h = std::min(mode->w, mode->h);
        return w <= 1280 && h <= 800;
    }
    return false;
}

} // namespace

int AutomaticPercent(bool handheld) { return handheld ? 100 : 80; }

InterfaceSize::InterfaceSize(core::settings::ISettings &settings) : settings_(settings) {
    chosen_ = Percent(settings_.Get("ui_scale"));
    automatic_ = AutomaticPercent(Handheld());
    if (const char *forced = SDL_getenv("INFINITY_UI_SCALE")) forced_ = Percent(forced);
}

float InterfaceSize::Scale() const {
    const int percent = forced_ ? forced_ : chosen_ ? chosen_ : automatic_;
    return static_cast<float>(percent) / 100.0f;
}

void InterfaceSize::Choose(int percent) {
    chosen_ = Percent(std::to_string(percent));
    settings_.Set("ui_scale", chosen_ ? std::to_string(chosen_) : "");
    if (on_change) on_change();
}

} // namespace infinity::app
