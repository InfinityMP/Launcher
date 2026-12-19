#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <string_view>

namespace infinity::ui {

// SDL's keys and mouse buttons by the names a game's settings file gives them (core::games::IsKeyName); "" and
// SDL_SCANCODE_UNKNOWN for one without a counterpart.
std::string KeyName(SDL_Scancode key);
SDL_Scancode KeyByName(std::string_view name);
std::string MouseName(int sdl_button);

} // namespace infinity::ui
