#include <doctest/doctest.h>

#include "core/games/SetupEvents.h"

using namespace infinity::core::games;
using Kind = SetupEvent::Kind;

TEST_CASE("mkw-recomp setup lines") {
    auto p = MakeSetupProtocolParser(SetupProtocol::MkwLines);
    CHECK(p->Parse("step romfs")->kind == Kind::Step);
    CHECK(p->Parse("step romfs")->step == "romfs");
    CHECK(p->Parse("skip check")->kind == Kind::Skip);
    const auto progress = p->Parse("progress 512 2048\r");
    REQUIRE(progress);
    CHECK(progress->fraction == doctest::Approx(0.25));
    CHECK(p->Parse("done")->kind == Kind::Done);
    const auto error = p->Parse("error space need 30 GB free on D:");
    REQUIRE(error);
    CHECK(error->code == "space");
    CHECK(error->label == "need 30 GB free on D:");
    CHECK_FALSE(p->Parse("compiling 812 files"));
    CHECK_FALSE(p->Parse("progress x y"));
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

TEST_CASE("mtf-recompiled installer JSON events") {
    auto p = MakeSetupProtocolParser(SetupProtocol::MtfJson);
    const auto start = p->Parse(R"({"type":"start","t":0.1,"steps":["check","extract","build"]})");
    REQUIRE(start);
    CHECK(start->count == 3);
    CHECK(p->Parse(R"({"type":"step","step":"extract","state":"started"})")->kind == Kind::Step);
    CHECK(p->Parse(R"({"type":"step","step":"check","state":"skipped","reason":"done"})")->kind == Kind::Skip);
    CHECK_FALSE(p->Parse(R"({"type":"step","step":"check","state":"done"})"));
    CHECK(p->Parse(R"({"type":"progress","step":"build","phase":"c","done":3,"total":4})")->fraction == doctest::Approx(0.75));
    CHECK(p->Parse(R"({"type":"error","id":"check.disk_space","params":{}})")->code == "check.disk_space");
    CHECK(p->Parse(R"({"type":"end","result":"ok","seconds":12})")->kind == Kind::Done);
    CHECK(p->Parse(R"({"type":"end","result":"cancelled"})")->code == "cancelled");
    CHECK_FALSE(p->Parse("not json"));
    CHECK_FALSE(p->Parse("{broken"));
}
