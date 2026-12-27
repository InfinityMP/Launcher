#pragma once

#include <memory>
#include <span>
#include <string>

#include "core/system/Notifier.h"

namespace infinity::ui {

// The launcher's icon in the system tray, with a menu (open, quit), and the notifications that come from it. Everything on the
// window's thread, whose events move it.
class ISystemTray : public core::system::INotifier {
  public:
    enum class Asked { None, Open, Quit };
    // The icon is there. Where it could not be yet (the desktop is still starting), it is tried again now and then.
    virtual bool Here() = 0;
    virtual void Words(const std::string &title, const std::string &open, const std::string &quit) = 0;
    virtual Asked Take() = 0; // what the player chose since the last time
};

// The system's: Windows' notification area, or the desktop's on Linux (none on one without it). icon: a PNG, for Linux.
// title: the launcher's name.
std::unique_ptr<ISystemTray> MakeSystemTray(std::span<const unsigned char> icon, const std::string &title);

} // namespace infinity::ui
