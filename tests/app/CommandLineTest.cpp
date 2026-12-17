#include <doctest/doctest.h>

#include "app/CommandLine.h"

using infinity::app::ParseCommandLine;

TEST_CASE("no arguments: the defaults") {
    const auto r = ParseCommandLine({});
    REQUIRE(r.Ok());
    CHECK(r.options.page.empty());
    CHECK(r.options.screenshot.empty());
    CHECK(r.options.screenshot_frame == 30);
    CHECK_FALSE(r.options.fullscreen);
}

TEST_CASE("every option is read") {
    const auto r = ParseCommandLine({"--page", "gallery", "--shot", "out.png", "--shot-frame", "5", "--size", "1920x1080", "--fullscreen"});
    REQUIRE(r.Ok());
    CHECK(r.options.page == "gallery");
    CHECK(r.options.screenshot == "out.png");
    CHECK(r.options.screenshot_frame == 5);
    CHECK(r.options.width == 1920);
    CHECK(r.options.height == 1080);
    CHECK(r.options.fullscreen);
}

TEST_CASE("mistakes are refused with a reason") {
    CHECK_FALSE(ParseCommandLine({"--page"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--size", "big"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--size", "0x10"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--shot-frame", "0"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--shot-frame", "5x"}).Ok());
    const auto unknown = ParseCommandLine({"--nope"});
    CHECK(unknown.error == "unknown option --nope");
}
