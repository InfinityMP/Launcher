#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace infinity::app {

struct Options {
    std::string page;                   // --page <id>: open this page first (development, screenshots)
    std::filesystem::path screenshot;   // --shot <file.png>: save a frame and quit
    int screenshot_frame = 30;          // --shot-frame <n>: which frame (the first ones animate in)
    int width = 0, height = 0;          // --size <w>x<h>
    bool fullscreen = false;            // --fullscreen
    std::string setup;                  // --setup <game>: set it up without a window, then quit
    std::filesystem::path copy;         // --copy <file or folder>: the player's copy for --setup
    std::filesystem::path install;      // --install <folder>: where --setup installs a new game
    bool in_place = false;              // --in-place: --setup reads the copy where it is (no copy into the install)
    bool play = false;                  // --play: start the game once --setup made it ready
    bool show_help = false, show_version = false;
};

struct ParseResult {
    Options options;
    std::string error; // empty: parsed
    bool Ok() const { return error.empty(); }
};

ParseResult ParseCommandLine(const std::vector<std::string> &args);
std::string Usage();

} // namespace infinity::app
