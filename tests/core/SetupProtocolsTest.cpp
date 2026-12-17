#include <doctest/doctest.h>

#include "core/games/SetupEvents.h"

using namespace infinity::core::games;
using Kind = SetupEvent::Kind;

TEST_CASE("Recomp Launcher prepare protocol") {
    auto p = MakeSetupProtocolParser(SetupProtocol::RecompLauncher);
    const auto progress = p->Parse("progress 0.312500 Copying RomFS\r");
    REQUIRE(progress);
    CHECK(progress->kind == Kind::Progress);
    CHECK(progress->whole);
    CHECK(progress->fraction == doctest::Approx(0.3125));
    CHECK(progress->label == "Copying RomFS");
    CHECK(p->Parse("progress 1 Setup complete")->fraction == doctest::Approx(1.0));
    const auto wrong = p->Parse("wrong-input game not Mario Kart World 1.9.0");
    REQUIRE(wrong);
    CHECK(wrong->kind == Kind::Error);
    CHECK(wrong->code == "wrong-input");
    CHECK(wrong->step == "game");
    CHECK(wrong->label == "not Mario Kart World 1.9.0");
    CHECK_FALSE(p->Parse("error space need 30 GB")); // a log line: the exit code says it failed
    CHECK_FALSE(p->Parse("progress soon"));
}

TEST_CASE("SpaceAnimalsRecomp setup lines") {
    auto p = MakeSetupProtocolParser(SetupProtocol::StarFoxLines);
    const auto steps = p->Parse("@etapes verifier,extraire,compiler");
    REQUIRE(steps);
    CHECK(steps->kind == Kind::Steps);
    CHECK(steps->count == 3);
    CHECK(p->Parse("@etape compiler")->step == "compiler");
    CHECK(p->Parse("@saute extraire")->kind == Kind::Skip);
    CHECK(p->Parse("@progres 0.375")->fraction == doctest::Approx(0.375));
    CHECK(p->Parse("@info romfs")->label == "romfs");
    CHECK(p->Parse("@fini 1520")->kind == Kind::Done);
    CHECK(p->Parse("@erreur OSError: disk full")->label == "OSError: disk full");
    CHECK_FALSE(p->Parse("@ok compiler"));
    CHECK_FALSE(p->Parse("clang -O2 ..."));
}

TEST_CASE("mkw-recomp's own setup lines (the copy read where it is)") {
    auto p = MakeSetupProtocolParser(SetupProtocol::Steps);
    const auto step = p->Parse("step romfs\r");
    REQUIRE(step);
    CHECK(step->kind == Kind::Step);
    CHECK(step->step == "romfs");
    CHECK(p->Parse("skip exefs")->kind == Kind::Skip);
    const auto progress = p->Parse("progress 250 1000");
    REQUIRE(progress);
    CHECK(progress->kind == Kind::Progress);
    CHECK_FALSE(progress->whole);
    CHECK(progress->fraction == doctest::Approx(0.25));
    CHECK(p->Parse("done")->kind == Kind::Done);
    const auto version = p->Parse("error version 1.3.0 is not known");
    REQUIRE(version);
    CHECK(version->code == "wrong-input");
    CHECK(version->step == "version");
    CHECK(version->label == "1.3.0 is not known");
    CHECK(p->Parse("error failed zig: out of memory")->code == "failed");
    CHECK_FALSE(p->Parse("progress 1 0"));
    CHECK_FALSE(p->Parse("generate: 412 chunks"));
}

TEST_CASE("Metroid Dread setup lines (percent, stage|detail)") {
    auto p = MakeSetupProtocolParser(SetupProtocol::PercentLines);
    const auto progress = p->Parse("@@P 42.5 Compiling the game|unit 12 of 40\r\n");
    REQUIRE(progress);
    CHECK(progress->kind == SetupEvent::Kind::Progress);
    CHECK(progress->whole);
    CHECK(progress->fraction == doctest::Approx(0.425));
    CHECK(progress->label == "Compiling the game");
    const auto error = p->Parse("@@E The compiler stopped: out of memory");
    REQUIRE(error);
    CHECK(error->kind == SetupEvent::Kind::Error);
    CHECK(error->label == "The compiler stopped: out of memory");
    REQUIRE(p->Parse("@@D"));
    CHECK(p->Parse("@@D")->kind == SetupEvent::Kind::Done);
    CHECK_FALSE(p->Parse("clang: compiling unit 12"));
    CHECK_FALSE(p->Parse("@@P many Compiling"));
}
