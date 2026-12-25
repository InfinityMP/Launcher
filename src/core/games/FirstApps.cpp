#include "core/games/FirstApps.h"

namespace infinity::core::games {

const FirstApps &AppsFromBefore() {
    static const FirstApps apps = {
        {"mkwmp", "mkw", "mkwmp", "", 5483943},
        {"starfoxmp", "starfox", "starfoxmp", "", 5529362},
        {"spyagentmp", "goldeneye", "spyagentmp", "", 34306},
        {"mtfrecompmp", "mtf", "mtfmp", "", 5504602},
        {"diablo3mp", "diablo3", "diablo3mp", "", 5269529},
        {"metroidcoop", "dread", "coop", "", 5257930},
        {"deluxekartmp", "mk8", "", "mk8-online", 5249545},
        {"opensmashmp", "ssbu", "", "opensmash", 5245293},
        {"overbright", "overbright", "", "", 29882},
        {"friendsofduty", "friendsofduty", "", "", 3374},
    };
    return apps;
}

} // namespace infinity::core::games
