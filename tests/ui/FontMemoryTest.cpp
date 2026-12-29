#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "core/platform/MappedFile.h"
#include "ui/kit/text/kit_text.h"

namespace fs = std::filesystem;
using infinity::core::platform::MappedFile;

TEST_CASE("fonts: a face is used where it lies at every size, never copied (30 sizes of a CJK font took 2 GB)") {
    static constexpr ImWchar kLetters[] = {0x0041, 0x005A, 0};
    const kit::FontData face = kit::EmbeddedNunito(kit::Weight::Regular);
    REQUIRE(face.size > 1024);
    kit::FontFallback more;
    more.font = face, more.ranges = kLetters;
    kit::FontSpec spec;
    spec.scale = 0.5f;
    spec.fallbacks = {more};
    kit::FontSet *set = kit::BuildFonts(spec);
    REQUIRE(set);
    REQUIRE(set->atlas->Sources.Size == static_cast<int>(2 * set->bakes.size()));
    int of_ours = 0;
    for (const ImFontConfig &source : set->atlas->Sources) {
        CHECK_FALSE(source.FontDataOwnedByAtlas);
        of_ours += source.FontData == face.data;
    }
    CHECK(of_ours >= static_cast<int>(set->bakes.size()));
    kit::FreeFonts(set);
    CHECK(static_cast<const unsigned char *>(face.data)[face.size - 1] == static_cast<const unsigned char *>(kit::EmbeddedNunito(kit::Weight::Regular).data)[face.size - 1]);
}

TEST_CASE("mapped file: what is in it, and nothing where there is none") {
    const fs::path file = fs::temp_directory_path() / "infinity-mapped-file-test.bin";
    const std::string text(10000, 'x');
    std::ofstream(file, std::ios::binary) << text << "end";
    {
        const MappedFile mapped(file);
        CHECK(mapped.Bytes() == text + "end");
    }
    std::ofstream(file, std::ios::binary | std::ios::trunc).flush();
    CHECK(MappedFile(file).Bytes().empty());
    CHECK(fs::remove(file)); // nothing holds it any more
    CHECK(MappedFile(file).Bytes().empty());
    CHECK(MappedFile(fs::path()).Bytes().empty());
    CHECK(MappedFile(fs::temp_directory_path()).Bytes().empty());
}
