#pragma once

#include <string>
#include <vector>

namespace infinity::core::platform {

// Starts the launcher again, as it was started (the same program, the same arguments), once this one is about to
// end: on Linux the AppImage when it runs from one ($APPIMAGE, its own variables taken off so the new one mounts
// itself), else /proc/self/exe, replacing this process (exec); on Windows a new process, this one then ends. false
// when it could not (this one simply ends).
bool RestartSelf(const std::vector<std::string> &args);

} // namespace infinity::core::platform
