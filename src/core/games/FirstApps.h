#pragma once

#include <string_view>
#include <vector>

// The apps whose games this launcher had before games came as apps, and what it does for them beside what their infinity.json
// says. A new app needs nothing here, and a line goes once its mod signs players in by itself, with the Infinity SDK.
namespace infinity::core::games {

struct FirstApp {
    std::string_view app;     // "mkwmp"
    std::string_view game;    // the game it is of, for a library from before that does not name the app
    std::string_view mod;     // its mod's folder: the copies there are go on as this app's, and it is given the player's account ("" none)
    std::string_view adapter; // the launcher's own part that starts it (LaunchAdapter.h; "" none)
};
using FirstApps = std::vector<FirstApp>;

const FirstApps &AppsFromBefore();

} // namespace infinity::core::games
