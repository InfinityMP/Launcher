#include "ui/host/InputNames.h"

#include <utility>

namespace infinity::ui {

namespace {

// Besides the letters and the digits. The pairs are those of mkw-recomp's runtime/input/input_sdl.c (v0.1.26, MIT): the
// punctuation keys by their place on a US keyboard.
constexpr std::pair<std::string_view, SDL_Scancode> kNamed[] = {
    {"space", SDL_SCANCODE_SPACE},         {"tab", SDL_SCANCODE_TAB},
    {"lshift", SDL_SCANCODE_LSHIFT},       {"lctrl", SDL_SCANCODE_LCTRL},
    {"up", SDL_SCANCODE_UP},               {"down", SDL_SCANCODE_DOWN},
    {"left", SDL_SCANCODE_LEFT},           {"right", SDL_SCANCODE_RIGHT},
    {"enter", SDL_SCANCODE_RETURN},        {"backspace", SDL_SCANCODE_BACKSPACE},
    {"rshift", SDL_SCANCODE_RSHIFT},       {"rctrl", SDL_SCANCODE_RCTRL},
    {"lalt", SDL_SCANCODE_LALT},           {"capslock", SDL_SCANCODE_CAPSLOCK},
    {"insert", SDL_SCANCODE_INSERT},       {"delete", SDL_SCANCODE_DELETE},
    {"home", SDL_SCANCODE_HOME},           {"end", SDL_SCANCODE_END},
    {"pageup", SDL_SCANCODE_PAGEUP},       {"pagedown", SDL_SCANCODE_PAGEDOWN},
    {"f2", SDL_SCANCODE_F2},               {"f3", SDL_SCANCODE_F3},
    {"f4", SDL_SCANCODE_F4},               {"f5", SDL_SCANCODE_F5},
    {"f6", SDL_SCANCODE_F6},               {"f7", SDL_SCANCODE_F7},
    {"f9", SDL_SCANCODE_F9},               {"f12", SDL_SCANCODE_F12},
    {"num_add", SDL_SCANCODE_KP_PLUS},     {"num_sub", SDL_SCANCODE_KP_MINUS},
    {"num_mul", SDL_SCANCODE_KP_MULTIPLY}, {"num_div", SDL_SCANCODE_KP_DIVIDE},
    {"num_decimal", SDL_SCANCODE_KP_PERIOD}, {"minus", SDL_SCANCODE_MINUS},
    {"equals", SDL_SCANCODE_EQUALS},       {"lbracket", SDL_SCANCODE_LEFTBRACKET},
    {"rbracket", SDL_SCANCODE_RIGHTBRACKET}, {"semicolon", SDL_SCANCODE_SEMICOLON},
    {"apostrophe", SDL_SCANCODE_APOSTROPHE}, {"comma", SDL_SCANCODE_COMMA},
    {"period", SDL_SCANCODE_PERIOD},       {"slash", SDL_SCANCODE_SLASH},
    {"backslash", SDL_SCANCODE_BACKSLASH}, {"grave", SDL_SCANCODE_GRAVE},
};

} // namespace

SDL_Scancode KeyByName(std::string_view name) {
    const auto digit = [](char c, SDL_Scancode zero, SDL_Scancode one) { // SDL has 1 to 9, then 0
        return c == '0' ? zero : static_cast<SDL_Scancode>(one + (c - '1'));
    };
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') return static_cast<SDL_Scancode>(SDL_SCANCODE_A + (name[0] - 'a'));
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') return digit(name[0], SDL_SCANCODE_0, SDL_SCANCODE_1);
    if (name.size() == 4 && name.starts_with("num") && name[3] >= '0' && name[3] <= '9') return digit(name[3], SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_1);
    for (const auto &[known, key] : kNamed)
        if (known == name) return key;
    return SDL_SCANCODE_UNKNOWN;
}

std::string KeyName(SDL_Scancode key) {
    if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) return std::string(1, static_cast<char>('a' + (key - SDL_SCANCODE_A)));
    if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9) return std::string(1, static_cast<char>('1' + (key - SDL_SCANCODE_1)));
    if (key >= SDL_SCANCODE_KP_1 && key <= SDL_SCANCODE_KP_9) return std::string("num") + static_cast<char>('1' + (key - SDL_SCANCODE_KP_1));
    if (key == SDL_SCANCODE_0) return "0";
    if (key == SDL_SCANCODE_KP_0) return "num0";
    for (const auto &[name, known] : kNamed)
        if (known == key) return std::string(name);
    return {};
}

std::string MouseName(int sdl_button) {
    switch (sdl_button) {
    case SDL_BUTTON_LEFT: return "mouse_l";
    case SDL_BUTTON_RIGHT: return "mouse_r";
    case SDL_BUTTON_MIDDLE: return "mouse_m";
    case SDL_BUTTON_X1: return "mouse_x1";
    case SDL_BUTTON_X2: return "mouse_x2";
    default: return {};
    }
}

} // namespace infinity::ui
