#include "app/HomeLayout.h"

#include <cstdlib>
#include <string>

namespace infinity::app {

namespace {
constexpr const char *kKey = "home_layout";
} // namespace

HomeLayout::HomeLayout(core::settings::ISettings &settings, const core::system::SystemReport &system, bool handheld)
    : settings_(settings), locked_(system.steam_deck || system.gamescope), handheld_(handheld || locked_) {
    if (const char *forced = std::getenv("INFINITY_HOME_LAYOUT")) forced_ = std::string(forced) == "desktop" ? 1 : 0;
}

bool HomeLayout::Desktop() const {
    if (locked_) return false;
    if (forced_ >= 0) return forced_ == 1;
    const std::string kept = settings_.Get(kKey);
    if (kept == "desktop") return true;
    if (kept == "bigscreen") return false;
    return !handheld_;
}

void HomeLayout::Switch() {
    if (locked_) return;
    const bool desktop = !Desktop();
    forced_ = -1;
    settings_.Set(kKey, desktop ? "desktop" : "bigscreen");
}

} // namespace infinity::app
