#include "core/platform/SteamSession.h"

#include "core/platform/Paths.h"

namespace infinity::core::platform {

namespace {

bool Set(const EnvLookup &env, const char *name) {
    const auto v = env(name);
    return v && !v->empty();
}

bool Is(const EnvLookup &env, const char *name, std::string_view value) {
    const auto v = env(name);
    return v && *v == value;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.remove_suffix(1);
    return s;
}

} // namespace

SteamSession ReadSteamSession(const EnvLookup &env) {
    SteamSession s;
    s.started_by_steam = Set(env, "SteamGameId") || Set(env, "SteamAppId");
    s.gamepad_ui = Is(env, "SteamGamepadUI", "1") || Is(env, "SteamTenfoot", "1");
    const auto desktop = env("XDG_CURRENT_DESKTOP");
    s.gamescope = Set(env, "GAMESCOPE_WAYLAND_DISPLAY") || (desktop && (*desktop == "gamescope" || *desktop == "Gamescope"));
    s.steam_deck = Is(env, "SteamDeck", "1");
    return s;
}

std::optional<std::string> CurrentEnv(const char *name) {
    const std::filesystem::path v = EnvPath(name); // the wide variant on Windows
    if (v.empty()) return std::nullopt;
    return ToUtf8(v);
}

SteamSession CurrentSteamSession() { return ReadSteamSession(CurrentEnv); }

std::string DesktopAddress(const std::string &address, const SteamSession &session) {
    const bool web = address.starts_with("https://") || address.starts_with("http://");
    return web && session.Console() ? "steam://openurl/" + address : address;
}

std::string SteamVideoDriver(const EnvLookup &env) {
    const SteamSession s = ReadSteamSession(env);
    if (!s.started_by_steam || s.gamescope) return {};
    if (Set(env, "SDL_VIDEO_DRIVER") || Set(env, "SDL_VIDEODRIVER") || Is(env, "INFINITY_STEAM_X11", "0")) return {};
    return Set(env, "WAYLAND_DISPLAY") && Set(env, "DISPLAY") ? "x11" : "";
}

bool SteamDeckBoard(std::string_view vendor, std::string_view product) {
    product = Trim(product);
    return Trim(vendor) == "Valve" && (product == "Jupiter" || product == "Galileo");
}

} // namespace infinity::core::platform
