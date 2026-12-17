#pragma once

#include <vector>

namespace infinity::ui {

// How large the launcher is drawn, as the Settings page sees it: a percent of the size made for a handheld's screen.
class IInterfaceSize {
  public:
    virtual ~IInterfaceSize() = default;
    // The sizes offered, in percent, smallest first.
    virtual std::vector<int> Options() const = 0;
    // The player's choice (0: automatic).
    virtual int Chosen() const = 0;
    // What automatic is on this computer (100 on a handheld, less on a desktop's screen).
    virtual int Automatic() const = 0;
    // Resizes the launcher at once and keeps the choice (0: automatic).
    virtual void Choose(int percent) = 0;
};

} // namespace infinity::ui
