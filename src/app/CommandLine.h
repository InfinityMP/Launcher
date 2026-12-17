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
