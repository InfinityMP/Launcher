#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ui/host/InputCapture.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// SDL's events and controllers as one kit::Input per frame: every connected controller by its own button labels
// (a pad whose east button reads A, as Nintendo's, accepts with it), the keyboard, the mouse and one finger as the
// pointer. Adapted from mkw-recomp's runtime/ui/shell/host/shell_input.cpp (MIT).
// The system clipboard, for a field edited in place.
class SdlClipboard final : public kit::IClipboard {
  public:
    std::string Get() override;
    void Set(const std::string &text) override;
};

class SdlInput final : public IInputCapture {
  public:
    SdlInput();
    ~SdlInput() override;
    SdlInput(const SdlInput &) = delete;
    SdlInput &operator=(const SdlInput &) = delete;

    // (Re)opens the controllers; call on SDL_EVENT_GAMEPAD_ADDED / REMOVED.
    void RefreshPads();
    void Event(const SDL_Event &e);
    // The frame's input. `typing`: the on-screen keyboard is up (letters go to its field, not to buttons);
    // `in_place`: a field is edited in place (every key goes to it, with Ctrl and Shift, and the typed text).
    kit::Input Take(bool typing, bool in_place = false);

    // The controller in use (its glyphs in the hint bar) and which face button accepts on it.
    kit::PadFamily Family() const;
    kit::FaceLayout Layout() const;

    void StartCapture(CaptureKind kind) override;
    void StopCapture() override;
    std::optional<Press> TakePress() override;
    std::string KeyCharacter(const std::string &name) const override;
    core::games::PadLayout ControllerLayout() const override;

  private:
    static constexpr int kPads = 8;
    int PadInUse() const;
    void CaptureEvent(const SDL_Event &e);
    uint32_t PadButtonsDown() const; // every controller's, a bit for each of kCaptured's

    // a capture in progress: its press, and the controllers' buttons down at the last look
    std::optional<CaptureKind> capture_;
    std::optional<Press> press_;
    uint32_t capture_down_ = 0;
    uint32_t released_first_ = 0; // buttons held when a capture ended: not the launcher's until let go

    std::array<SDL_Gamepad *, kPads> pads_{};
    std::array<bool, kPads> east_accepts_{};
    int last_pad_ = -1;
    uint32_t pad_held_ = 0, key_pressed_ = 0, key_held_ = 0;
    std::vector<kit::KeyPress> keys_;
    bool typing_ = false, in_place_ = false;
    std::string text_;
    bool pointer_valid_ = false, pointer_down_ = false, pressed_ = false, released_ = false, touch_ = false, back_ = false;
    bool finger_down_ = false, finger_gone_ = false;
    SDL_FingerID finger_ = 0;
    float x_ = 0, y_ = 0, wheel_ = 0;
    uint64_t last_ms_ = 0;
};

} // namespace infinity::ui
