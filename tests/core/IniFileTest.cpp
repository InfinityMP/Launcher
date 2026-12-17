#include <doctest/doctest.h>

#include "core/config/IniFile.h"

using infinity::core::config::IniFile;

TEST_CASE("ini: reads keys without letter case or the prefix; the last line wins") {
    const IniFile ini = IniFile::Parse("# mkw-recomp settings\nFULLSCREEN = 1\nmkw_vsync=0\n; old\nFullscreen = 0\n", "MKW_");
    CHECK(ini.Get("fullscreen") == "0");
    CHECK(ini.Get("MKW_VSYNC") == "0");
    CHECK(ini.Get("vsync") == "0");
    CHECK_FALSE(ini.Get("missing").has_value());
}

TEST_CASE("ini: a change touches only its line, and keeps comments, order and line ends") {
    IniFile ini = IniFile::Parse("\xEF\xBB\xBF# top\r\nA = 1\r\n\r\nB=2\r\n", "");
    ini.Set("a", "5");
    ini.Set("B", "x y");
    CHECK(ini.Text() == "\xEF\xBB\xBF# top\r\nA = 5\r\n\r\nB=x y\r\n");
}

TEST_CASE("ini: a new key goes before the first section; a new section at the end") {
    IniFile ini = IniFile::Parse("A = 1\n\n[video]\nW = 1280\n", "");
    ini.Set("NEW", "1");
    ini.Set("H", "720", "video");
    ini.Set("volume", "80", "audio");
    CHECK(ini.Text() == "A = 1\nNEW = 1\n\n[video]\nW = 1280\nH = 720\n\n[audio]\nvolume = 80\n");
}

TEST_CASE("ini: duplicate keys collapse to one; remove drops them all") {
    IniFile ini = IniFile::Parse("K = 1\nX = 0\nK = 2\n", "");
    ini.Set("K", "3");
    CHECK(ini.Text() == "X = 0\nK = 3\n");
    ini.Remove("k");
    CHECK(ini.Text() == "X = 0\n");
}

TEST_CASE("ini: an empty file gets its first key") {
    IniFile ini = IniFile::Parse("", "MKW_");
    ini.Set("MODS", "mkwmp");
    CHECK(ini.Text() == "MODS = mkwmp\n");
    CHECK(ini.All().at("MODS") == "mkwmp");
}
