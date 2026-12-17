#pragma once

#include <string_view>

namespace kit {
class Ui;
}

namespace infinity::ui {

// One screen of the launcher. A page gets what it needs through its constructor (the composition root wires it) and
// draws itself every frame through the kit. It asks the navigator to move elsewhere; it never owns other pages.
class IPage {
  public:
    virtual ~IPage() = default;

    // Stable id: what --page names, and what the focus memory is kept under.
    virtual std::string_view Id() const = 0;

    // Shown for the first time or again (returned to after the page above it went).
    virtual void OnEnter() {}
    // Another page went on top of it, or it is leaving.
    virtual void OnLeave() {}

    // Draws the page between kit::Ui::BeginFrame and EndFrame, in stage units.
    virtual void Frame(kit::Ui &ui) = 0;

    // Back was pressed and nothing on the page used it. true: handled; false: the navigator goes back.
    virtual bool OnBack() { return false; }
};

} // namespace infinity::ui
