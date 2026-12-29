#include "app/FramePace.h"

namespace infinity::app {

int FrameEvery(const FramePace &now) {
    if (now.minimised) return 500;                   // nobody sees it: what the pages do as they are drawn goes on
    if (now.quiet_ms < 1000) return 0;               // the wheel over a window that is not the active one, too
    if (!now.active) return now.moving ? 100 : 200;  // beside another program: a progress still moves
    if (now.moving) return 0;
    return 33;                                       // the focus ring turns, once in 5 s: 30 a second are smooth
}

} // namespace infinity::app
