#pragma once

#include <optional>

#include "core/system/SystemStatus.h"

namespace infinity::ui {

// The machine's battery and network for the top bar, as last read (never blocks).
struct DeviceSnapshot {
    std::optional<core::system::BatteryStatus> battery; // none: a desktop
    core::system::NetworkStatus network;
};

class IDeviceStatus {
  public:
    virtual ~IDeviceStatus() = default;
    virtual DeviceSnapshot Snapshot() const = 0;
};

} // namespace infinity::ui
