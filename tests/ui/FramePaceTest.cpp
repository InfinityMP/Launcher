#include <doctest/doctest.h>

#include "app/FramePace.h"

using namespace infinity::app;

TEST_CASE("frames: as fast as the screen while something moves or the player is at it, few beside another program") {
    FramePace now;
    CHECK(FrameEvery(now) == 0); // the player just did something
    now.quiet_ms = 5000;
    const int still = FrameEvery(now);
    CHECK((still >= 16 && still <= 34)); // the ring turns smoothly
    now.moving = true;
    CHECK(FrameEvery(now) == 0);
    now.active = false;
    const int beside = FrameEvery(now);
    CHECK(beside >= 100);
    now.moving = false;
    CHECK(FrameEvery(now) >= beside);
    now.quiet_ms = 0;
    CHECK(FrameEvery(now) == 0); // the wheel turned over it
    now.minimised = true;
    CHECK(FrameEvery(now) >= 200);
}
