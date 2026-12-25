#include "core/games/FirstApps.h"

namespace infinity::core::games {

const FirstApps &AppsFromBefore() {
    static const FirstApps apps = {
        {"mkwmp", "mkw", "mkwmp", ""},
        {"starfoxmp", "starfox", "starfoxmp", ""},
        {"spyagentmp", "goldeneye", "spyagentmp", ""},
        {"mtfrecompmp", "mtf", "mtfmp", ""},
        {"diablo3mp", "diablo3", "diablo3mp", ""},
        {"metroidcoop", "dread", "coop", ""},
        {"deluxekartmp", "mk8", "", "mk8-online"},
        {"opensmashmp", "ssbu", "", "opensmash"},
        {"overbright", "overbright", "", ""},
        {"friendsofduty", "friendsofduty", "", ""},
    };
    return apps;
}

} // namespace infinity::core::games
