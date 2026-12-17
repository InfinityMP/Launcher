// Ported from MKWMP's launcher (github.com/anarqz/mkwmp, launcher/src/Mkwmp.App/Platform/SystemStatus.cs, at
// 3089d454~1), released under MIT in this repo by its author.
#include "core/system/SystemStatus.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <roapi.h>
#include <winstring.h>

#include <vector>
#endif

namespace infinity::core::system {

namespace fs = std::filesystem;

namespace {

std::string FirstLine(const fs::path &file) {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

#if defined(_WIN32)

std::optional<BatteryStatus> WindowsBattery() {
    SYSTEM_POWER_STATUS s{};
    // BatteryFlag 128: no system battery; 255 / percent 255: unknown; 8: charging. ACLineStatus 1: on the charger.
    if (!GetSystemPowerStatus(&s) || (s.BatteryFlag & 128) || s.BatteryFlag == 255 || s.BatteryLifePercent > 100) return std::nullopt;
    BatteryStatus b;
    b.percent = s.BatteryLifePercent;
    b.source = (s.BatteryFlag & 8) ? BatteryStatus::Source::Charging : s.ACLineStatus == 1 ? BatteryStatus::Source::PluggedIn : BatteryStatus::Source::OnBattery;
    return b;
}

// The internet connection's Wi-Fi signal bars (0..5), or -1: NetworkInformation.GetInternetConnectionProfile(),
// IsWlanConnectionProfile and GetSignalBars(), through WinRT's ABI (combase, loaded when first needed). Not the WLAN
// API: since Windows 11 24H2 its calls that return the network's name count as location access (the "location in
// use" icon); signal bars do not.
int WifiSignalBars() {
    using RoGetActivationFactoryFn = HRESULT(WINAPI *)(HSTRING, REFIID, void **);
    using WindowsCreateStringFn = HRESULT(WINAPI *)(PCNZWCH, UINT32, HSTRING *);
    using WindowsDeleteStringFn = HRESULT(WINAPI *)(HSTRING);
    using CoIncrementMTAUsageFn = HRESULT(WINAPI *)(void **);
    static void *statics = nullptr;
    static bool failed = false;
    if (failed) return -1;
    if (!statics) {
        HMODULE combase = LoadLibraryW(L"combase.dll");
        auto activate = combase ? reinterpret_cast<RoGetActivationFactoryFn>(reinterpret_cast<void *>(GetProcAddress(combase, "RoGetActivationFactory"))) : nullptr;
        auto create = combase ? reinterpret_cast<WindowsCreateStringFn>(reinterpret_cast<void *>(GetProcAddress(combase, "WindowsCreateString"))) : nullptr;
        auto destroy = combase ? reinterpret_cast<WindowsDeleteStringFn>(reinterpret_cast<void *>(GetProcAddress(combase, "WindowsDeleteString"))) : nullptr;
        auto mta = combase ? reinterpret_cast<CoIncrementMTAUsageFn>(reinterpret_cast<void *>(GetProcAddress(combase, "CoIncrementMTAUsage"))) : nullptr;
        void *cookie = nullptr;
        if (!activate || !create || !destroy || !mta || mta(&cookie) < 0) return failed = true, -1;
        static const wchar_t kClass[] = L"Windows.Networking.Connectivity.NetworkInformation";
        HSTRING name = nullptr;
        if (create(kClass, static_cast<UINT32>(std::size(kClass) - 1), &name) < 0) return failed = true, -1;
        static const GUID kStatics = {0x5074F851, 0x950D, 0x4165, {0x9C, 0x15, 0x36, 0x56, 0x19, 0x48, 0x1E, 0xEA}};
        const HRESULT hr = activate(name, kStatics, &statics);
        destroy(name);
        if (hr < 0 || !statics) return failed = true, statics = nullptr, -1;
    }
    // a vtable's slot n of a COM object
    auto slot = [](void *object, int n) { return (*static_cast<void ***>(object))[n]; };
    using GetPointer = HRESULT(STDMETHODCALLTYPE *)(void *, void **);
    using GetByte = HRESULT(STDMETHODCALLTYPE *)(void *, unsigned char *);
    using Query = HRESULT(STDMETHODCALLTYPE *)(void *, REFIID, void **);
    using Release = ULONG(STDMETHODCALLTYPE *)(void *);
    void *profile = nullptr, *profile2 = nullptr, *bars = nullptr;
    int out = -1;
    // INetworkInformationStatics: IInspectable (0-5), GetConnectionProfiles (6), GetInternetConnectionProfile (7)
    if (reinterpret_cast<GetPointer>(slot(statics, 7))(statics, &profile) >= 0 && profile) {
        static const GUID kProfile2 = {0xE2045145, 0x4C9F, 0x400C, {0x91, 0x50, 0x7E, 0xC7, 0xD6, 0xE2, 0x88, 0x8A}};
        unsigned char wlan = 0, value = 0;
        // IConnectionProfile2: IsWwanConnectionProfile (6), IsWlanConnectionProfile (7), ..., GetSignalBars (11);
        // IReference<byte>: IInspectable (0-5), get_Value (6)
        if (reinterpret_cast<Query>(slot(profile, 0))(profile, kProfile2, &profile2) >= 0 && profile2 &&
            reinterpret_cast<GetByte>(slot(profile2, 7))(profile2, &wlan) >= 0 && wlan &&
            reinterpret_cast<GetPointer>(slot(profile2, 11))(profile2, &bars) >= 0 && bars &&
            reinterpret_cast<GetByte>(slot(bars, 6))(bars, &value) >= 0)
            out = std::clamp(static_cast<int>(value), 0, 5);
    }
    for (void *p : {bars, profile2, profile})
        if (p) reinterpret_cast<Release>(slot(p, 2))(p);
    return out;
}

NetworkStatus WindowsNetwork() {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer(size);
    auto *list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    ULONG r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_MULTICAST, nullptr, list, &size);
    if (r == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
        r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_MULTICAST, nullptr, list, &size);
    }
    if (r != NO_ERROR) return {};
    bool wired = false, wifi = false, other = false;
    for (auto *a = list; a; a = a->Next) {
        // up, with a gateway (it reaches beyond itself), not the loopback or a tunnel
        if (a->OperStatus != IfOperStatusUp || !a->FirstGatewayAddress || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL) continue;
        if (a->IfType == IF_TYPE_ETHERNET_CSMACD) wired = true;
        else if (a->IfType == IF_TYPE_IEEE80211) wifi = true;
        else other = true;
    }
    if (wired) return {NetworkStatus::Kind::Wired, 0};
    if (wifi) {
        const int bars = WifiSignalBars();
        return {NetworkStatus::Kind::Wifi, bars < 0 ? 3 : WindowsBars(bars)};
    }
    // a link of another kind (USB tethering, a VM adapter) still reaches the internet
    return other ? NetworkStatus{NetworkStatus::Kind::Wired, 0} : NetworkStatus{};
}

#endif

} // namespace

int QualityBars(double quality) { return quality >= 60 ? 3 : quality >= 35 ? 2 : quality > 0 ? 1 : 0; }
int WindowsBars(int bars) { return bars >= 4 ? 3 : bars >= 2 ? 2 : bars > 0 ? 1 : 0; }

// /sys/class/power_supply: a supply of type Battery (scope not Device: a controller's, a mouse's) gives capacity and
// status; a Mains or USB supply online means the charger is in.
std::optional<BatteryStatus> ReadLinuxBattery(const std::string &power_supply) {
    std::error_code ec;
    std::optional<BatteryStatus> battery;
    bool mains = false;
    for (fs::directory_iterator it(power_supply, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path dir = it->path();
        const std::string type = FirstLine(dir / "type");
        if (type == "Mains" || type == "USB") {
            if (FirstLine(dir / "online") == "1") mains = true;
            continue;
        }
        if (type != "Battery" || FirstLine(dir / "scope") == "Device" || battery) continue;
        const std::string capacity = FirstLine(dir / "capacity");
        if (capacity.empty()) continue;
        BatteryStatus b;
        b.percent = std::clamp(std::atoi(capacity.c_str()), 0, 100);
        const std::string status = FirstLine(dir / "status");
        b.source = status == "Charging" ? BatteryStatus::Source::Charging
                   : status == "Full" || status == "Not charging" ? BatteryStatus::Source::PluggedIn
                                                                   : BatteryStatus::Source::OnBattery;
        battery = b;
    }
    if (battery && mains && battery->source == BatteryStatus::Source::OnBattery) battery->source = BatteryStatus::Source::PluggedIn;
    return battery;
}

// /proc/net/wireless lists the connected Wi-Fi interfaces with a link quality (0..70 on most drivers); otherwise an
// interface of a device (not the loopback, not a bridge or a VPN) whose operstate is up is a wired link.
NetworkStatus ReadLinuxNetwork(const std::string &proc_wireless, const std::string &sys_net) {
    {
        std::ifstream in(proc_wireless);
        std::string line;
        for (int n = 0; std::getline(in, line); ++n) {
            if (n < 2) continue; // the two heading lines
            std::istringstream words(line);
            std::string name, status, link;
            if (!(words >> name >> status >> link)) continue;
            const double quality = std::atof(link.c_str());
            if (quality > 0) return {NetworkStatus::Kind::Wifi, QualityBars(quality / 70.0 * 100)};
        }
    }
    std::error_code ec;
    for (fs::directory_iterator it(sys_net, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path dir = it->path();
        if (dir.filename() == "lo" || fs::exists(dir / "wireless", ec) || !fs::exists(dir / "device", ec)) continue;
        if (FirstLine(dir / "operstate") == "up") return {NetworkStatus::Kind::Wired, 0};
    }
    return {};
}

std::optional<BatteryStatus> ReadBattery() {
#if defined(_WIN32)
    return WindowsBattery();
#else
    return ReadLinuxBattery("/sys/class/power_supply");
#endif
}

NetworkStatus ReadNetwork() {
#if defined(_WIN32)
    return WindowsNetwork();
#else
    return ReadLinuxNetwork("/proc/net/wireless", "/sys/class/net");
#endif
}

} // namespace infinity::core::system
