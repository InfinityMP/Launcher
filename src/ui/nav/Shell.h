#pragma once

#include "core/online/OnlineStatus.h"
#include "ui/nav/DeviceStatus.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// What the shell's pages show around the games: the launcher's logo, the avatars, the machine's battery and network,
// and the network's games (who plays, on which servers).
struct ShellServices {
    IBrandArt &brand;
    IRemotePictures &pictures;
    IDeviceStatus &device;
    core::online::IOnlineStatus &online;
};

} // namespace infinity::ui