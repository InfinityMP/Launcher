#pragma once

#include <string>
#include <vector>

namespace infinity::core::platform {

// What of the launcher's environment is its own package's, not the computer's. From an AppImage: its runtime's APPDIR
// (the mount, $TMPDIR/.mount_*, or the folder --appimage-extract-and-run made), and the lib/ beside the program an AppRun
// may put first in LD_LIBRARY_PATH.
struct PackageFolders {
    std::string appdir;                 // $APPDIR; empty when not from an AppImage
    std::vector<std::string> libraries; // the program's own lib/ folders: only taken out of LD_LIBRARY_PATH
};

// Who a child is. A program (a game, its runner, a setup) runs as Steam would start it: Steam's overlay (LD_PRELOAD)
// and Steam's runtime stay. A desktop program (xdg-open, then the browser or the file manager it picks) gets the
// session's own environment back.
enum class ChildKind { Program, Desktop };

// The environment ("NAME=value" entries) for a child, from the launcher's own (mkw-recomp's linux_sys.c desktop_env,
// MKWMP's updater):
// - the AppImage runtime's APPIMAGE, APPDIR, ARGV0 and OWD go. A recomp reads APPIMAGE to update itself, make its
//   shortcut and register its links: with the launcher's it would take the launcher's AppImage for its own (and write
//   its update over it);
// - every list of folders (LD_LIBRARY_PATH, LD_PRELOAD, PATH, XDG_DATA_DIRS...) loses those under APPDIR or an
//   AppImage's mount (/.mount_*), LD_LIBRARY_PATH also the program's lib/ folders and its empty entries (the current
//   folder to ld.so); a list left empty goes, as does any other variable naming a place in the package: a system
//   program would load our libraries instead of its own, from a mount gone when the launcher quits;
// - Desktop: LD_PRELOAD goes (Steam's overlay in a browser, as SDL_OpenURL does), and LD_LIBRARY_PATH is the one Steam
//   saved before its runtime (SYSTEM_LD_LIBRARY_PATH), else the current one without the runtime's folders.
std::vector<std::string> ChildEnvironment(const std::vector<std::string> &env, const PackageFolders &own, ChildKind kind);

#if !defined(_WIN32)
// This process's environment, and its package folders ($APPDIR, the lib/ beside /proc/self/exe).
std::vector<std::string> CurrentEnvironment();
PackageFolders CurrentPackageFolders();
#endif

} // namespace infinity::core::platform
