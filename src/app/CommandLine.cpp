#include "app/CommandLine.h"

#include <charconv>

#include "core/online/Untrusted.h"
#include "core/platform/Paths.h"

namespace infinity::app {

namespace {

bool ParseInt(const std::string &text, int *out) {
    const char *end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, *out);
    return ec == std::errc() && ptr == end;
}

bool ParseSize(const std::string &text, int *w, int *h) {
    const auto x = text.find('x');
    if (x == std::string::npos) return false;
    return ParseInt(text.substr(0, x), w) && ParseInt(text.substr(x + 1), h) && *w > 0 && *h > 0;
}

} // namespace

ParseResult ParseCommandLine(const std::vector<std::string> &args) {
    ParseResult result;
    Options &o = result.options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string &arg = args[i];
        const auto value = [&](std::string *out) {
            if (i + 1 >= args.size()) {
                result.error = arg + " needs a value";
                return false;
            }
            *out = args[++i];
            return true;
        };
        std::string v;
        if (arg == "--help" || arg == "-h") {
            o.show_help = true;
        } else if (arg == "--version") {
            o.show_version = true;
        } else if (arg == "--fullscreen") {
            o.fullscreen = true;
        } else if (arg == "--tray") {
            o.tray = true;
        } else if (arg == "--setup") {
            if (!value(&o.setup)) return result;
        } else if (arg == "--copy") {
            if (!value(&v)) return result;
            o.copy = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--input") {
            if (!value(&v)) return result;
            const size_t eq = v.find('=');
            if (eq == 0 || eq == std::string::npos || eq + 1 == v.size()) {
                result.error = "--input needs <id>=<file>, as nsp.keys=prod.keys";
                return result;
            }
            o.inputs[v.substr(0, eq)] = infinity::core::platform::FromUtf8(v.substr(eq + 1));
        } else if (arg == "--accept") {
            if (!value(&v)) return result;
            o.accept.push_back(v);
        } else if (arg == "--accept-community") {
            o.accept_community = true;
        } else if (arg == "--install") {
            if (!value(&v)) return result;
            o.install = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--library") {
            if (!value(&v)) return result;
            o.library = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--check-library") {
            if (!value(&v)) return result;
            o.check_library = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--check-manifest") {
            if (!value(&v)) return result;
            o.check_manifest = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--app") {
            if (!value(&o.app)) return result;
        } else if (arg == "--data-folder") {
            if (!value(&v)) return result;
            o.data_folder = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--in-place") {
            o.in_place = true;
        } else if (arg == "--play") {
            o.play = true;
        } else if (arg == "--room") {
            if (!value(&o.room)) return result;
            if (!core::online::IsPlace(o.room)) {
                result.error = "--room needs a room's code or a server's address, as K7Q2-M9XD or https://play.example.net:7000";
                return result;
            }
        } else if (arg == "--drive") {
            if (!value(&o.drive)) return result;
        } else if (arg == "--drive-template") {
            o.drive_template = true;
        } else if (arg == "--page") {
            if (!value(&o.page)) return result;
        } else if (arg == "--shot") {
            if (!value(&v)) return result;
            o.screenshot = infinity::core::platform::FromUtf8(v);
        } else if (arg == "--shot-frame") {
            if (!value(&v)) return result;
            if (!ParseInt(v, &o.screenshot_frame) || o.screenshot_frame < 1) {
                result.error = "--shot-frame needs a frame number from 1";
                return result;
            }
        } else if (arg == "--size") {
            if (!value(&v)) return result;
            if (!ParseSize(v, &o.width, &o.height)) {
                result.error = "--size needs <width>x<height>, as 1920x1080";
                return result;
            }
        } else {
            result.error = "unknown option " + arg;
            return result;
        }
    }
    return result;
}

std::string Usage() {
    return "Usage: infinity-launcher [options]\n"
           "  --fullscreen          start full screen\n"
           "  --tray                start in the system tray, without the window\n"
           "  --setup <game>        set up a game (by its id: mkw) without a window, then quit\n"
           "  --copy <path>         your copy of the game, for --setup\n"
           "  --input <id>=<file>   another file --setup needs, repeated (nsp.keys, nsp.game and nsp.update: the copy as NSP files)\n"
           "  --accept <option>     accept a license the game's build needs, for --setup (it says which, and where to read it)\n"
           "  --accept-community    --setup may install a community mod, at your own risk: Infinity doesn't check it\n"
           "  --in-place            read the copy where it is (a .nup on a share) instead of copying it\n"
           "  --install <folder>    where --setup installs a new game\n"
           "  --play                start the game once --setup made it ready\n"
           "  --room <place>        a room's code or a server's address --play starts the game straight into (or --page game:<id>)\n"
           "  --drive <address>     a file drive (its drive.json) --setup downloads the game's files from first\n"
           "  --drive-template      print a drive.json listing every game's files to fill in, then quit\n"
           "  --data-folder <dir>   keep the launcher's data there (settings, library, logs; infinity.ini aside)\n"
           "  --library <folder>    add the games of this folder (a game library, for whoever is making one)\n"
           "  --check-library <dir> say what is wrong with a game library, then quit (0: nothing)\n"
           "  --check-manifest <f>  say what is wrong with an app's infinity.json, then quit (0: nothing)\n"
           "  --app <id>            the app --check-manifest's file is of (a game the launcher has can be one app's alone)\n"
           "  --page <id>           open this page first (game:<id>: that game's page)\n"
           "  --shot <file.png>     save a frame as a picture and quit\n"
           "  --shot-frame <n>      the frame to save (default 30)\n"
           "  --size <w>x<h>        the window's size in pixels\n"
           "  --version             print the version\n"
           "  --help                print this\n";
}

} // namespace infinity::app
