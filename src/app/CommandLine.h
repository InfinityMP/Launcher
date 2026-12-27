#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/config/DataLocation.h"
#include "core/games/RecompManifest.h"

namespace infinity::app {

struct Options {
    std::string page;                   // --page <id>: open this page first (development, screenshots)
    std::filesystem::path screenshot;   // --shot <file.png>: save a frame and quit
    int screenshot_frame = 30;          // --shot-frame <n>: which frame (the first ones animate in)
    int width = 0, height = 0;          // --size <w>x<h>
    bool fullscreen = false;            // --fullscreen
    bool tray = false;                  // --tray: start without the window, in the system tray (what starts with the system)
    std::string setup;                  // --setup <game>: set it up without a window, then quit
    std::filesystem::path copy;         // --copy <file or folder>: the player's copy for --setup
    core::games::InputPaths inputs;     // --input <id>=<file>, repeated: the other files --setup needs (nsp.keys, nsp.game, nsp.update)
    std::filesystem::path install;      // --install <folder>: where --setup installs a new game
    std::vector<std::string> accept;    // --accept <option>, repeated: the licenses of --setup's build the player accepts
    bool accept_community = false;      // --accept-community: --setup may install a community mod
    bool in_place = false;              // --in-place: --setup reads the copy where it is (no copy into the install)
    bool play = false;                  // --play: start the game once --setup made it ready
    std::string room;                   // --room <place>: the room or server --play (or --page game:<id>) starts the game straight into
    std::string drive;                  // --drive <address>: the file drive --setup takes the files from first
    bool drive_template = false;        // --drive-template: print a drive.json to fill, then quit
    std::filesystem::path library;      // --library <folder>: a game library, whose games come before the apps'
    std::filesystem::path check_library; // --check-library <folder>: say what is wrong with one, then quit
    std::filesystem::path check_manifest; // --check-manifest <infinity.json>: say what is wrong with an app's, then quit
    std::string app;                    // --app <id>: the app it is of
    std::filesystem::path data_folder;  // --data-folder <folder>: the launcher's data there (infinity.ini aside)
    core::config::DataFolder data;      // where the data is (main resolves it; not a command line option)
    std::filesystem::path program_dir;  // the launcher's folder (an AppImage's: the folder it is in)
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
