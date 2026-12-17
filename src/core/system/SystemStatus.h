#pragma once

#include <optional>
#include <string>

namespace infinity::core::system {

// The battery and the network, as a handheld's top bar shows them. Every read is cheap and never fails: what cannot
// be read is no battery, or no network.
struct BatteryStatus {
    enum class Source { OnBattery, Charging, PluggedIn } source = Source::OnBattery; // PluggedIn: full, or held
    int percent = 0;
};

struct NetworkStatus {
    enum class Kind { Offline, Wifi, Wired } kind = Kind::Offline;
    int bars = 0; // Wi-Fi: 0..3; else 0
};

// The machine's own battery (not a controller's), or nothing on a desktop.
std::optional<BatteryStatus> ReadBattery();
NetworkStatus ReadNetwork();

// ---- the Linux files they are read from (exposed for the tests): /sys/class/power_supply, /proc/net/wireless and
// /sys/class/net, at a root ("/" on the machine).
std::optional<BatteryStatus> ReadLinuxBattery(const std::string &power_supply);
NetworkStatus ReadLinuxNetwork(const std::string &proc_wireless, const std::string &sys_net);
// A Wi-Fi link quality (0..100) to bars (0..3); Windows' bars (0..5, the taskbar's) to the same.
int QualityBars(double quality);
int WindowsBars(int bars);

} // namespace infinity::core::system
