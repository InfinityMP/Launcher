#pragma once

#include <cstdint>

namespace infinity::app {

// How the launcher looks as a frame ends, for when the next one is due.
struct FramePace {
    bool minimised = false;
    bool active = true;    // the window the player is in
    bool moving = false;   // something is on its way: drawn as often as the screen shows it
    uint64_t quiet_ms = 0; // since the player last did anything
};

// From one frame's start to the next's, in ms; 0: at once, as fast as the screen. Whatever the player does ends the wait. Pure.
int FrameEvery(const FramePace &now);

} // namespace infinity::app
