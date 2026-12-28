#include "core/platform/DesktopOpen.h"

#include <windows.h>

#include <shellapi.h>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::platform {

bool RunProgram(const std::filesystem::path &program) {
    const std::wstring file = program.wstring(), folder = program.parent_path().wstring();
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"open";
    info.lpFile = file.c_str();
    info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) return true;
    const DWORD error = GetLastError();
    if (error == ERROR_CANCELLED) return true; // the player said no to Windows' own question
    log::Warning("desktop: {} not started: error {}", ToUtf8(program), error);
    return false;
}

} // namespace infinity::core::platform