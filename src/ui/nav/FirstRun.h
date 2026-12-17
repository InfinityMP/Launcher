#pragma once

namespace infinity::ui {

// Whether the player went through the welcome's choices (the language, the look) once: a player who signs out later
// starts again at Sign in with Discord.
class IFirstRun {
  public:
    virtual ~IFirstRun() = default;
    virtual bool Welcomed() const = 0;
    // Kept at once.
    virtual void MarkWelcomed() = 0;
};

} // namespace infinity::ui
