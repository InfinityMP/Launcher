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

TEST_CASE("toml: a flat file's values read without quotes or comments, written as TOML, the rest kept") {
    IniFile toml = IniFile::Parse("# GoldenEye 007 PC settings.\r\nfullscreen = false\r\ngpu_plugin = \"xenos\" # the renderer\r\n"
                                  "ge_mouse_sens = 1.0\r\nname = 'Bond'\r\nescaped = \"a \\\"b\\\" \\\\ c\"\r\n\r\n[extra]\r\nx = \"y\"\r\n",
                                  "", IniFile::Syntax::Toml);
    CHECK(toml.Get("fullscreen") == "false");
    CHECK(toml.Get("gpu_plugin") == "xenos");
    CHECK(toml.Get("ge_mouse_sens") == "1.0");
    CHECK(toml.Get("name") == "Bond");
    CHECK(toml.Get("escaped") == "a \"b\" \\ c");
    CHECK(toml.All().at("gpu_plugin") == "xenos");

    toml.Set("fullscreen", "true");
    toml.Set("gpu_plugin", "1");        // a string stays one, its comment stays
    toml.Set("ge_mouse_sens", "1.50");
    toml.Set("vsync", "false");         // new keys: before the first table
    toml.Set("player", "Agent \"006\"");
    toml.Set("code", "007");            // not a TOML number: a string
    toml.Set("mods", "1", {}, true);    // asked as text
    CHECK(toml.Text() == "# GoldenEye 007 PC settings.\r\nfullscreen = true\r\ngpu_plugin = \"1\" # the renderer\r\n"
                         "ge_mouse_sens = 1.50\r\nname = 'Bond'\r\nescaped = \"a \\\"b\\\" \\\\ c\"\r\nvsync = false\r\n"
                         "player = \"Agent \\\"006\\\"\"\r\ncode = \"007\"\r\nmods = \"1\"\r\n\r\n[extra]\r\nx = \"y\"\r\n");
    CHECK(IniFile::Parse(toml.Text(), "", IniFile::Syntax::Toml).Get("player") == "Agent \"006\"");

    // the same text read as ini keeps its quotes
    CHECK(IniFile::Parse("a = \"b\"\n").Get("a") == "\"b\"");
}
