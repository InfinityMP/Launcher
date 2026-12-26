#include <doctest/doctest.h>

#include "app/CommandLine.h"
#include "core/platform/Paths.h"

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
    CHECK_FALSE(ParseCommandLine({"--input", "nsp.keys"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--input", "=a.keys"}).Ok());
    CHECK(ParseCommandLine({"--input", "nsp.keys=a.keys", "--input", "nsp.game=b.nsp"}).options.inputs.size() == 2);
    const auto unknown = ParseCommandLine({"--nope"});
    CHECK(unknown.error == "unknown option --nope");
}

TEST_CASE("a room to start straight into: its code, or a server's address") {
    CHECK(ParseCommandLine({"--setup", "mkw", "--play", "--room", "K7Q2-M9XD"}).options.room == "K7Q2-M9XD");
    CHECK_FALSE(ParseCommandLine({"--setup", "mkw", "--accept", "community"}).options.accept_community); // a license by that name
    CHECK(ParseCommandLine({"--setup", "mkw", "--accept-community"}).options.accept_community);
    CHECK(ParseCommandLine({"--room", "https://play.example.net:7000"}).options.room == "https://play.example.net:7000");
    CHECK_FALSE(ParseCommandLine({"--room", "a b"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--room"}).Ok());
}

TEST_CASE("a game library folder: to run with, or to check") {
    const auto run = ParseCommandLine({"--library", "games"});
    REQUIRE(run.Ok());
    CHECK(run.options.library == "games");
    const auto check = ParseCommandLine({"--check-library", "games"});
    REQUIRE(check.Ok());
    CHECK(check.options.check_library == "games");
    CHECK(ParseCommandLine({"--check-manifest", "infinity.json"}).options.check_manifest == "infinity.json");
    CHECK_FALSE(ParseCommandLine({"--check-manifest"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--library"}).Ok());
    CHECK_FALSE(ParseCommandLine({"--check-library"}).Ok());
}

TEST_CASE("a folder with accents in its name is read as it is") {
    const auto r = ParseCommandLine({"--install", "Juegos \xC3\xB1", "--shot", "\xC3\xA9.png"}); // UTF-8
    REQUIRE(r.Ok());
    CHECK(infinity::core::platform::ToUtf8(r.options.install) == "Juegos \xC3\xB1");
    CHECK(infinity::core::platform::ToUtf8(r.options.screenshot) == "\xC3\xA9.png");
}
