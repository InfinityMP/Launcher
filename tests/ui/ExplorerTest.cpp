// The explorer's path rules (ported from mkw-recomp's tests/runtime/ui/pages/explorer/test_explorer.cpp).
#include <doctest/doctest.h>

#include "ui/explorer/Explorer.h"

using namespace infinity::ui;

TEST_CASE("explorer: parents, joins and names, Windows and Unix alike") {
    CHECK(PathParent("/home/deck/Downloads") == "/home/deck");
    CHECK(PathParent("/home") == "/");
    CHECK(PathParent("/") == "");
    CHECK(PathParent("C:\\Users\\me") == "C:\\Users");
    CHECK(PathParent("C:\\Users") == "C:\\");
    CHECK(PathParent("C:\\") == "");
    CHECK(PathParent("D:") == "");
    CHECK(PathJoin("/home/deck", "a b") == "/home/deck/a b");
    CHECK(PathJoin("/", "run") == "/run");
    CHECK(PathJoin("C:\\", "Games") == "C:\\Games");
    CHECK(PathJoin("C:\\Games\\", "MKW") == "C:\\Games\\MKW");
    CHECK(PathName("/home/deck/") == "deck");
    CHECK(PathName("C:\\") == "C:");
    CHECK(PathName("/") == "/");
}

TEST_CASE("explorer: a network share (\\\\server\\share) is a root, its folders under it") {
    CHECK(PathIsRoot("\\\\nas\\games"));
    CHECK(PathParent("\\\\nas\\games\\mkw") == "\\\\nas\\games");
    CHECK(PathParent("\\\\nas\\games") == "");
    CHECK(PathJoin("\\\\nas\\games", "mkw.nup") == "\\\\nas\\games\\mkw.nup");
    CHECK(PathUnder("\\\\NAS\\Games\\mkw.nup", "\\\\nas\\games"));
}

TEST_CASE("explorer: under, roots, the natural order, sizes and dates") {
    CHECK(PathUnder("/home/deck/x", "/home/deck"));
    CHECK(PathUnder("/home/deck", "/home/deck/"));
    CHECK_FALSE(PathUnder("/home/deckard", "/home/deck"));
    CHECK(PathUnder("c:\\users\\Me", "C:\\Users"));
    CHECK_FALSE(PathUnder("/Home/deck", "/home"));
    CHECK(PathIsRoot("/"));
    CHECK(PathIsRoot("C:\\"));
    CHECK(PathIsRoot("D:"));
    CHECK_FALSE(PathIsRoot("/home"));
    CHECK(NaturalLess("track2", "track10"));
    CHECK(NaturalLess("Alpha", "beta"));
    CHECK_FALSE(NaturalLess("beta", "Alpha"));
    CHECK(NaturalLess("a", "a1"));
    CHECK(NaturalLess("Track", "track") != NaturalLess("track", "Track")); // a stable order
    CHECK(FsSizeText(512) == "512 B");
    CHECK(FsSizeText(1500) == "2 KB");
    CHECK(FsSizeText(8000000) == "8.0 MB");
    CHECK(FsSizeText(-1).empty());
    CHECK(FsDateText(0).empty());
    CHECK(FsDateText(1795262400).size() == 10);
}
