#pragma once

#include <string>

namespace infinity::ui {

// A folder as a file:// address ("C:\Games" is file:///C:/Games).
std::string FolderUrl(const std::string &folder);

// Hands an address (a web page, a file:// folder) to the desktop's own program: the browser, the file manager.
// Windows and macOS: SDL_OpenURL. Linux: an xdg-open of the launcher's own (core::platform::OpenWithDesktop): SDL's
// runs with the AppImage's libraries and Steam's runtime in LD_LIBRARY_PATH, which the browser or the file manager it
// starts would load instead of their own; and under Steam's gamepad UI a web page goes to Steam's browser
// (steam://openurl/), the desktop's would open behind Steam or nowhere. false when nothing could open it.
bool OpenInDesktop(const std::string &address);

} // namespace infinity::ui
