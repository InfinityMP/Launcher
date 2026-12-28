#include <doctest/doctest.h>

#include "ui/kit/text/kit_icons.h"

TEST_CASE("icon paths read SVG's relative commands and packed numbers") {
    // a relative square: m then l / h / v / z
    auto square = kit::ParseIconPath("m2 2h10v10H2z");
    REQUIRE(square.size() == 1);
    CHECK(square[0].closed);
    REQUIRE(square[0].points.size() == 4);
    CHECK(square[0].points[2].x == doctest::Approx(12));
    CHECK(square[0].points[2].y == doctest::Approx(12));
    // packed numbers (".5.5", "-1-2") and an arc's flags with nothing after them
    auto packed = kit::ParseIconPath("M1 1l.5.5-1-2a1 1 0 00.5.5");
    REQUIRE(packed.size() == 1);
    CHECK(packed[0].points[1].x == doctest::Approx(1.5f));
    CHECK(packed[0].points[2].y == doctest::Approx(-0.5f));
    CHECK(packed[0].points.back().x == doctest::Approx(1.0f));
    CHECK(packed[0].points.back().y == doctest::Approx(0.0f));
    // a second figure after z starts from where the first one began
    auto two = kit::ParseIconPath("M4 4h2v2zm10 0h2v2z");
    REQUIRE(two.size() == 2);
    CHECK(two[1].points[0].x == doctest::Approx(14));
    CHECK(kit::HasIcon("brand.discord"));
    CHECK(kit::HasIcon("brand.github"));
    CHECK((kit::HasIcon("fill.handheld") && kit::HasIcon("fill.gamepad"))); // a player's console, in a lobby
}
