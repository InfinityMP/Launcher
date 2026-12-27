#pragma once

#include <string>

namespace infinity::core::system {

struct Notification {
    std::string key; // whoever shows it knows it by this again when the player presses it
    std::string title, body;
};

// The system's own notifications (Windows' toasts, the Linux desktop's). What is told and when is not theirs to decide: a
// notification is shown as it comes. Every call returns at once.
class INotifier {
  public:
    virtual ~INotifier() = default;
    virtual bool Show(const Notification &what) = 0; // false: the system has no place for it now
    virtual std::string TakePressed() = 0;           // the key of one the player pressed since the last time, "" none
    // The player can be told something now, as far as the system says: no full screen game or presentation, no "do not disturb".
    virtual bool PlayerFree() const = 0;
};

} // namespace infinity::core::system
