#pragma once

#include <cstddef>

// How the launcher's games are doing: they are the apps Infinity lists (LiveLibrary.h), and the list comes in the background.
namespace infinity::core::games {

enum class LibraryState {
    Here,     // there are games
    Asking,   // none yet: the list is on its way
    NoAnswer, // none: it did not come, now or before
    Empty,    // none: it came, with nothing for this launcher
};

class ILibraryNews {
  public:
    virtual ~ILibraryNews() = default;
    // The list has others now than the games were put together from.
    virtual bool Others() const = 0;
    virtual LibraryState State() const = 0;
    // How many of the player's games are not among them: they stay as they are on this computer.
    virtual size_t Missing() const = 0;
    virtual void AskAgain() = 0;
};

} // namespace infinity::core::games
