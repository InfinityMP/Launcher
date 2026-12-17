#pragma once

namespace infinity::ui {

// Light or dark, as the Settings page sees it.
class IAppearance {
  public:
    enum class Mode { System, Dark, Light };
    virtual ~IAppearance() = default;
    virtual Mode Chosen() const = 0;
    // What System is on this computer now (Dark or Light).
    virtual Mode SystemMode() const = 0;
    // Repaints the launcher at once and keeps the choice.
    virtual void Choose(Mode mode) = 0;
};

} // namespace infinity::ui
