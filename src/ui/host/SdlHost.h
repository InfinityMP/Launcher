#pragma once

#include <SDL3/SDL.h>

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

struct HostOptions {
    std::string title = "Infinity Launcher";
    int width = 0, height = 0; // 0: 1280 x 720 at the display's scale, at most 90 % of its usable area
    bool fullscreen = false;   // also the default under Steam's Game Mode / Big Picture
    bool hidden = false;       // never shown (screenshots on a desktop session)
    bool away = false;         // not shown until Return (started in the system tray)
    std::span<const unsigned char> icon; // the window's, a PNG. Windows takes the program's own, in every size
};

// The window: SDL3 with SDL's renderer, Dear ImGui as the drawing layer only (no ImGui windows, widgets or input),
// and the kit's fonts baked for the window's size. A frame is BeginFrame, the kit's drawing, EndFrame.
class SdlHost {
  public:
    SdlHost() = default;
    ~SdlHost();
    SdlHost(const SdlHost &) = delete;
    SdlHost &operator=(const SdlHost &) = delete;

    // Opens the window. false with Error() saying why.
    bool Open(const HostOptions &options);
    const std::string &Error() const { return error_; }

    // Starts a frame: the fonts follow the window's size, ImGui gets a new frame. The draw list to give the kit, and
    // the target's size in pixels.
    ImDrawList *BeginFrame(kit::Ui &ui, uint64_t now_ms, float *pixel_w, float *pixel_h);
    // Renders what the kit drew over the theme's background (not shown yet: Present).
    void EndFrame(const kit::Ui &ui);
    // What the last EndFrame rendered, as a PNG. Before Present.
    bool SaveScreenshot(const std::filesystem::path &file);
    void Present();

    // Pointer events from window units to the renderer's pixels (on a scaled display they differ).
    void ToRenderCoordinates(SDL_Event *event) const;

    // The fonts merged into Nunito for the scripts it lacks (Arabic, a system CJK or Thai font); they are
    // baked again at the next frame. The data and ranges must stay alive until the next call.
    void SetFontFallbacks(std::vector<kit::FontFallback> fallbacks);

    bool IsFullscreen() const;
    // Steam's Game Mode or Big Picture is in front: full screen, never a window (SteamDeck=1 alone is not it: Steam sets
    // it in the Deck's Desktop Mode too).
    bool FullscreenOnly() const;
    void SetFullscreen(bool on);
    // The window put away (the launcher is in the system tray), and back: shown with the next frame drawn, in front.
    void Hide();
    void Return();
    bool IsAway() const { return away_; }
    // The player looks at it: shown, not minimised, and it has the keyboard.
    bool InFront() const;
    SDL_Window *Window() const { return window_; }
    SDL_Renderer *Renderer() const { return renderer_; }

  private:
    void SteamKeyboardHint();
    bool BuildFonts(kit::Ui &ui, float scale);
    void FollowScale(kit::Ui &ui, float scale, uint64_t now_ms);

    SDL_Window *window_ = nullptr;
    SDL_Renderer *renderer_ = nullptr;
    bool imgui_ = false, shown_ = false, never_show_ = false, away_ = false, to_front_ = false;
    kit::FontSet *fonts_ = nullptr;
    std::vector<kit::FontFallback> fallbacks_;
    float font_scale_ = 0, want_scale_ = 0;
    uint64_t want_since_ = 0;
    std::string error_;
};

} // namespace infinity::ui
