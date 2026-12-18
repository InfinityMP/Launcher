#include "ui/host/DesktopLinks.h"

#include <SDL3/SDL.h>

#include "core/log/Log.h"

#if defined(__linux__)
#include "core/platform/DesktopOpen.h"
#include "core/platform/SteamSession.h"
#endif

namespace infinity::ui {

std::string FolderUrl(const std::string &folder) {
    std::string url = folder;
    for (char &c : url)
        if (c == '\\') c = '/';
    return (url.starts_with('/') ? "file://" : "file:///") + url;
}

bool OpenInDesktop(const std::string &address) {
#if defined(__linux__)
    return core::platform::OpenWithDesktop(core::platform::DesktopAddress(address, core::platform::CurrentSteamSession()));
#else
    const bool ok = SDL_OpenURL(address.c_str());
    if (!ok) core::log::Warning("desktop: {} not opened: {}", address, SDL_GetError());
    return ok;
#endif
}

} // namespace infinity::ui
