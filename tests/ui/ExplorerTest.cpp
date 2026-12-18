// The explorer's path rules (ported from mkw-recomp's tests/runtime/ui/pages/explorer/test_explorer.cpp).
#include <doctest/doctest.h>

#include "ui/explorer/Explorer.h"
#include "core/shares/ShareAddress.h"
#include "ui/explorer/NetworkShares.h"

using namespace infinity::ui;
using infinity::core::shares::ParseShareAddress;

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
    CHECK(PathParent("\\\\nas\\games") == "\\\\nas"); // up from a share: its server's shares
    CHECK(PathParent("\\\\nas") == "");
    CHECK(IsServer("\\\\nas"));
    CHECK(IsServer("smb://nas"));
    CHECK_FALSE(IsServer("\\\\nas\\games"));
    CHECK_FALSE(IsServer("smb://nas/games"));
    CHECK(PathParent("smb://nas") == "");
    CHECK(PathJoin("\\\\nas\\games", "mkw.nup") == "\\\\nas\\games\\mkw.nup");
    CHECK(PathUnder("\\\\NAS\\Games\\mkw.nup", "\\\\nas\\games"));
}

TEST_CASE("explorer: network addresses as players type them") {
    CHECK(IsNetworkAddress("\\\\nas\\games"));
    CHECK(IsNetworkAddress("//nas/games"));
    CHECK(IsNetworkAddress("SMB://nas"));
    CHECK_FALSE(IsNetworkAddress("C:\\Games"));
    CHECK_FALSE(IsNetworkAddress("/home/deck"));
    CHECK_FALSE(IsNetworkAddress("\\\\"));

    auto a = ParseShareAddress("smb://me@nas.local/Game%20Copies/mkw/");
    REQUIRE(a);
    CHECK(a->server == "nas.local");
    CHECK(a->share == "Game Copies");
    CHECK(a->folder == "mkw");
    CHECK(a->Unc() == "\\\\nas.local\\Game Copies\\mkw");
    CHECK(a->Url() == "smb://nas.local/Game%20Copies/mkw");

    a = ParseShareAddress(" \"\\\\NAS\\games\\Mario Kart\\mkw.nup\" ");
    REQUIRE(a);
    CHECK(a->server == "NAS");
    CHECK(a->share == "games");
    CHECK(a->folder == "Mario Kart/mkw.nup");
    CHECK(a->Unc() == "\\\\NAS\\games\\Mario Kart\\mkw.nup");

    a = ParseShareAddress("//nas");
    REQUIRE(a);
    CHECK(a->share.empty());
    CHECK(a->Unc() == "\\\\nas");

    CHECK_FALSE(ParseShareAddress("C:\\Games"));
    CHECK_FALSE(ParseShareAddress("smb://"));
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

// This computer's shares and a server's: run by hand (infinity_tests -tc="*network*shares*" --no-skip); prints them.
TEST_CASE("network: this computer's shares, and the first one's server" * doctest::skip()) {
    NetworkShares shares("", "");
    const std::vector<FsPlace> places = shares.Places();
    for (const FsPlace &p : places) MESSAGE(p.path << "  (" << p.name << " on " << p.detail << ")");
    if (places.empty()) return;
    const auto a = ParseShareAddress(places[0].path);
    REQUIRE(a);
    const ShareResult r = shares.OpenKnown(places[0].path);
    MESSAGE("open: " << static_cast<int>(r.status) << " " << r.path << " " << r.detail);
    CHECK(r.status == ShareResult::Ok);
    const auto server = shares.ListServer("\\\\" + a->server);
    REQUIRE(server);
    for (const FsEntry &e : server->entries) MESSAGE("share: " << e.path);
    CHECK(server->problem == FsListing::None);
}