#include "ui/host/SdlHost.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include "core/log/Log.h"
#include "core/platform/SteamSession.h"
#include "imgui.h"

namespace infinity::ui {

namespace log = core::log;

namespace {

// Steam's Big Picture or Game Mode (the Deck): the window goes full screen, as Big Picture is.
bool SteamConsole() {
    const core::platform::SteamSession s = core::platform::CurrentSteamSession();
    return s.steam_deck || s.gamepad_ui;
}

// SDL's video, through XWayland when Steam started the launcher on a Wayland desktop (SteamVideoDriver: Steam gives
// the controller only to a window it sees); SDL's own choice when that driver does not start.
bool InitVideo() {
#if defined(__linux__)
    if (const std::string driver = core::platform::SteamVideoDriver(core::platform::CurrentEnv); !driver.empty()) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, driver.c_str());
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
            log::Info("window: started by Steam on a Wayland desktop: SDL's {} driver, so Steam gives it the controller", driver);
            return true;
        }
        log::Warning("window: SDL's {} driver does not start ({}): SDL's own choice", driver, SDL_GetError());
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
    }
#endif
    return SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
}

} // namespace

SdlHost::~SdlHost() {
    if (imgui_) {
        kit::FreeFonts(fonts_);
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

void SdlHost::SteamKeyboardHint() {
    if (!SteamConsole() && !core::platform::CurrentSteamSession().gamescope) return;
    SDL_SetHint(SDL_HINT_ENABLE_STEAM_SCREEN_KEYBOARD, "1");
    log::Info("window: Steam's on-screen keyboard for text fields");
}

bool SdlHost::Open(const HostOptions &options) {
    SDL_SetHint(SDL_HINT_APP_ID, "infinity-launcher");
    SDL_SetHint(SDL_HINT_APP_NAME, "Infinity Launcher");
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0"); // what closing the window does is the player's choice
    SteamKeyboardHint();
    if (!InitVideo()) {
        error_ = std::string("SDL could not start: ") + SDL_GetError();
        return false;
    }

    float display_scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (!(display_scale > 0)) display_scale = 1;
    int w = options.width, h = options.height;
    if (w <= 0 || h <= 0) {
        w = static_cast<int>(1280 * display_scale), h = static_cast<int>(720 * display_scale);
        SDL_Rect usable;
        if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
            const float fit = std::min(0.9f * static_cast<float>(usable.w) / static_cast<float>(w),
                                       0.9f * static_cast<float>(usable.h) / static_cast<float>(h));
            if (fit < 1) w = static_cast<int>(static_cast<float>(w) * fit), h = static_cast<int>(static_cast<float>(h) * fit);
        }
    }
    never_show_ = options.hidden;
    away_ = options.away && !options.hidden;
    // Game Mode (or Big Picture): always full screen; a desktop, the Deck's Desktop Mode too: a window
    const bool fullscreen = options.fullscreen || (FullscreenOnly() && !options.hidden);
    // hidden until its first frame is drawn: shown at creation it would be black for as long as the start takes
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    window_ = SDL_CreateWindow(options.title.c_str(), w, h, flags);
    if (!window_) {
        error_ = std::string("The window cannot open: ") + SDL_GetError();
        return false;
    }
#ifndef _WIN32
    if (!options.icon.empty())
        if (SDL_Surface *icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(options.icon.data(), options.icon.size()), true)) {
            SDL_SetWindowIcon(window_, icon);
            SDL_DestroySurface(icon);
        }
#endif
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) {
        error_ = std::string("No renderer for the window: ") + SDL_GetError();
        return false;
    }
    SDL_SetRenderVSync(renderer_, 1);
    SDL_SetWindowMinimumSize(window_, std::min(static_cast<int>(960 * display_scale), w), std::min(static_cast<int>(540 * display_scale), h));
    log::Info("window: SDL {}.{}.{}, video {}, renderer {}, {}x{}", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION,
              SDL_GetCurrentVideoDriver(), SDL_GetRendererName(renderer_), w, h);

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_);
    ImGui_ImplSDLRenderer3_Init(renderer_);
    kit::InstallBidi();
    imgui_ = true;
    return true;
}

bool SdlHost::BuildFonts(kit::Ui &ui, float scale) {
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    kit::FreeFonts(fonts_);
    kit::FontSpec spec;
    spec.scale = scale;
    spec.atlas = io.Fonts;
    spec.fallbacks = fallbacks_;
    fonts_ = kit::BuildFonts(spec);
    if (!fonts_ || !io.Fonts->Build()) return false;
    ImGui_ImplSDLRenderer3_DestroyFontsTexture();
    if (!ImGui_ImplSDLRenderer3_CreateFontsTexture()) return false;
    io.Fonts->ClearTexData(); // the texture has them now
    ui.SetFonts(fonts_);
    font_scale_ = scale;
    log::Info("window: fonts baked at {:.2f}, atlas {}x{}", scale, io.Fonts->TexWidth, io.Fonts->TexHeight);
    return true;
}

void SdlHost::SetFontFallbacks(std::vector<kit::FontFallback> fallbacks) {
    fallbacks_ = std::move(fallbacks);
    font_scale_ = 0; // baked again at the next frame
}

// The fonts follow the window's height. While a window is being resized the old bakes are drawn scaled until the
// size holds for 200 ms: baking every size takes a moment.
void SdlHost::FollowScale(kit::Ui &ui, float scale, uint64_t now_ms) {
    if (scale != want_scale_) want_scale_ = scale, want_since_ = now_ms;
    const bool first = font_scale_ <= 0;
    const bool resized = std::fabs(scale - font_scale_) > 0.005f * font_scale_ && now_ms - want_since_ >= 200;
    if (!first && !resized) return;
    if (!BuildFonts(ui, scale)) {
        ui.SetFonts(nullptr);
        log::Error("window: the font atlas could not be built at {:.2f}", scale);
    }
}

ImDrawList *SdlHost::BeginFrame(kit::Ui &ui, uint64_t now_ms, float *pixel_w, float *pixel_h) {
    int pw = 0, ph = 0;
    SDL_GetCurrentRenderOutputSize(renderer_, &pw, &ph);
    if (pw < 1 || ph < 1) pw = 1280, ph = 720; // minimised
    *pixel_w = static_cast<float>(pw), *pixel_h = static_cast<float>(ph);
    FollowScale(ui, kit::FitStage(*pixel_w, *pixel_h, ui.theme.m).scale, now_ms);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(*pixel_w, *pixel_h); // pixels: the stage follows the height
    io.DisplayFramebufferScale = ImVec2(1, 1);
    ImGui::NewFrame();
    return ImGui::GetBackgroundDrawList();
}

void SdlHost::EndFrame(const kit::Ui &ui) {
    ImGui::Render();
    const ImU32 back = kit::Col(ui.theme.pal.background);
    SDL_SetRenderDrawColor(renderer_, static_cast<Uint8>(back >> IM_COL32_R_SHIFT), static_cast<Uint8>(back >> IM_COL32_G_SHIFT),
                           static_cast<Uint8>(back >> IM_COL32_B_SHIFT), 255);
    SDL_RenderClear(renderer_);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
    // shown right before its first frame is presented (an unmapped Wayland surface may wait forever for a frame)
    if (!shown_ && !never_show_) {
        SDL_ShowWindow(window_), shown_ = true;
        if (std::exchange(to_front_, false)) {
            if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(window_); // it was minimised when it was closed
            SDL_RaiseWindow(window_);
        }
    }
}

void SdlHost::Present() { SDL_RenderPresent(renderer_); }

bool SdlHost::SaveScreenshot(const std::filesystem::path &file) {
    SDL_Surface *surface = SDL_RenderReadPixels(renderer_, nullptr);
    const bool ok = surface && SDL_SavePNG(surface, file.string().c_str());
    if (!ok) log::Error("screenshot: {} not saved: {}", file.string(), SDL_GetError());
    SDL_DestroySurface(surface);
    return ok;
}

void SdlHost::ToRenderCoordinates(SDL_Event *event) const { SDL_ConvertEventToRenderCoordinates(renderer_, event); }

bool SdlHost::IsFullscreen() const { return window_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0; }

bool SdlHost::FullscreenOnly() const { return core::platform::CurrentSteamSession().Console(); }

void SdlHost::Hide() {
    if (away_ || never_show_) return;
    SDL_HideWindow(window_);
    away_ = true, shown_ = false;
}

void SdlHost::Return() {
    if (std::exchange(away_, false)) {
        to_front_ = true;
        return;
    }
    if (never_show_ || !shown_) return;
    if (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(window_);
    SDL_RaiseWindow(window_);
}

bool SdlHost::InFront() const {
    const SDL_WindowFlags flags = window_ ? SDL_GetWindowFlags(window_) : 0;
    return !away_ && (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & SDL_WINDOW_MINIMIZED);
}

void SdlHost::SetFullscreen(bool on) {
    if (!on && FullscreenOnly()) return; // Game Mode has no windows
    if (window_) SDL_SetWindowFullscreen(window_, on);
}

} // namespace infinity::ui
