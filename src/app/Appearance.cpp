#include "app/Appearance.h"

#include <string>

#include <SDL3/SDL.h>

namespace infinity::app {

namespace {

using Mode = ui::IAppearance::Mode;

Mode Parse(const std::string &text) {
    if (text == "dark") return Mode::Dark;
    if (text == "light") return Mode::Light;
    return Mode::System;
}

const char *Name(Mode mode) {
    switch (mode) {
    case Mode::Dark: return "dark";
    case Mode::Light: return "light";
    case Mode::System: break;
    }
    return "";
}

} // namespace

Appearance::Appearance(core::settings::ISettings &settings) : settings_(settings) {
    chosen_ = Parse(settings_.Get("appearance"));
    if (const char *forced = SDL_getenv("INFINITY_THEME")) forced_ = Parse(forced);
    dark_ = Dark();
}

Appearance::Mode Appearance::SystemMode() const { return SDL_GetSystemTheme() == SDL_SYSTEM_THEME_LIGHT ? Mode::Light : Mode::Dark; }

bool Appearance::Dark() const {
    const Mode mode = forced_ != Mode::System ? forced_ : chosen_ != Mode::System ? chosen_ : SystemMode();
    return mode != Mode::Light;
}

bool Appearance::SystemChanged() {
    const bool now = Dark();
    if (now == dark_) return false;
    dark_ = now;
    return true;
}

void Appearance::Choose(Mode mode) {
    chosen_ = mode;
    settings_.Set("appearance", Name(mode));
    dark_ = Dark();
    if (on_change) on_change();
}

} // namespace infinity::app
