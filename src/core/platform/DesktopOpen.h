#pragma once

#include <filesystem>
#include <string>

namespace infinity::core::platform {

// Starts a program in its own folder, as a double-click does: it goes on by itself, and Windows asks for what it needs (an
// installer's administrator rights). On Linux without what is the launcher's own package's in its environment. false: it did not start.
bool RunProgram(const std::filesystem::path &program);

#if !defined(_WIN32)
// Hands an address (a web page, a file:// folder, a steam:// link) to the desktop's own program: xdg-open, else
// gio open (macOS: open), detached in a session of its own so a slow answer holds nothing up, with the environment of
// a desktop program (ChildEnvironment Desktop: none of the AppImage's libraries nor Steam's overlay in the browser or
// the file manager it starts). false when no such program could be started. Windows: SDL_OpenURL does it.
bool OpenWithDesktop(const std::string &address);
#endif

} // namespace infinity::core::platform
