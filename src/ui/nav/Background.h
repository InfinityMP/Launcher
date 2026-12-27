#pragma once

namespace infinity::ui {

// The launcher without its window: closed to the system tray, and started with the system.
class IBackground {
  public:
    virtual ~IBackground() = default;
    // The computer has a tray for it. Steam's Game Mode and Big Picture have none, and nothing here to choose.
    virtual bool HasTray() const = 0;
    virtual bool ClosesToTray() const = 0; // closing the window leaves the launcher in the tray; else it quits
    virtual void CloseToTray(bool on) = 0;
    virtual bool CanStartWithSystem() const = 0;
    virtual bool StartsWithSystem() const = 0;
    virtual bool StartWithSystem(bool on) = 0; // false: the system did not take it
};

} // namespace infinity::ui
