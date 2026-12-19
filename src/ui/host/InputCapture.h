#pragma once

#include <optional>
#include <string>

#include "core/games/RecompManifest.h"

namespace infinity::ui {

enum class CaptureKind { Key, Pad }; // a key or a mouse button; a controller's button

// The next press as the player makes it, for a page that asks which key or button an action gets. While a capture is on,
// the press is the page's alone: no button of the launcher, no click, no key of it.
class IInputCapture {
  public:
    virtual ~IInputCapture() = default;
    virtual void StartCapture(CaptureKind kind) = 0;
    virtual void StopCapture() = 0;
    struct Press {
        bool cancelled = false; // Esc
        std::string name;       // KeyBindings' names ("lshift", "mouse_x1"; "south", "zl")
    };
    // A press since the last call; what was held when the capture started is not one.
    virtual std::optional<Press> TakePress() = 0;

    // The character a key types on the keyboard in use, as a capital ("Q", ";"); "" for one that types none (or a space).
    virtual std::string KeyCharacter(const std::string &name) const = 0;
    // The layout of the controller in use: Nintendo's has A at the right.
    virtual core::games::PadLayout ControllerLayout() const = 0;
};

} // namespace infinity::ui
