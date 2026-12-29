// A name too long for its place (kit.h TextRoll): how it moves while its stop has the focus or the pointer.
#include <doctest/doctest.h>

#include "ui/kit/widgets/kit.h"

TEST_CASE("roll: a long name waits, moves to its end, waits there and comes back, again and again") {
    const float over = 220; // 2 s out
    CHECK(kit::RollAt(0, over) == 0);
    CHECK(kit::RollAt(700, over) == 0);
    CHECK(kit::RollAt(1700, over) == doctest::Approx(110));
    CHECK(kit::RollAt(2700, over) == doctest::Approx(220)); // its end, and still for a moment
    CHECK(kit::RollAt(3900, over) == doctest::Approx(220));
    const float back = kit::RollAt(4200, over);
    CHECK(back > 0);
    CHECK(back < 220);
    CHECK(kit::RollAt(4600, over) == 0); // the next round has begun
    for (uint64_t ms = 0; ms < 20000; ms += 16) {
        CHECK(kit::RollAt(ms, over) >= 0);
        CHECK(kit::RollAt(ms, over) <= over);
    }
}

TEST_CASE("roll: a name that has room does not move") {
    CHECK(kit::RollAt(5000, 0) == 0);
    CHECK(kit::RollAt(5000, -30) == 0);
}
