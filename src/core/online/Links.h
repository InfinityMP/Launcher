#pragma once

#include <string_view>

namespace infinity::core::online {

// Where the Infinity community meets.
inline constexpr std::string_view kDiscordInvite = "https://discord.gg/tseGvPmBED";
inline constexpr std::string_view kGitHub = "https://github.com/InfinityMP";
inline constexpr std::string_view kLauncherReleases = "https://github.com/InfinityMP/Launcher/releases";
inline constexpr std::string_view kLauncherSource = "https://github.com/InfinityMP/Launcher";
inline constexpr std::string_view kThirdPartyNotices = "https://github.com/InfinityMP/Launcher/blob/main/third_party/README.md";
// Infinity's app for the Nintendo Switch, which patches the games there (InfinityMP/infinity-switch): always its latest.
inline constexpr std::string_view kSwitchApp = "https://github.com/InfinityMP/infinity-switch/releases/latest/download/Infinity.nro";
// The npln core's attribution line (third_party/npln/ADDITIONAL-TERMS.md, section 1): shown as written, never translated.
inline constexpr std::string_view kNplnAttribution = "Built on NobodyPlaysLonelyNow by anarqz, https://github.com/InfinityMP/NobodyPlaysLonelyNow";
inline constexpr std::string_view kNplnSource = "https://github.com/InfinityMP/NobodyPlaysLonelyNow";

} // namespace infinity::core::online
