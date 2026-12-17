#include "core/platform/Restart.h"

#include "core/log/Log.h"

#if defined(_WIN32)
// GetModuleFileNameW keeps the name the program was started under: after an update renamed it aside, that name is
// the new one's.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "core/platform/Paths.h"
#else
#include <cstdlib>
#include <string_view>
#include <unistd.h>
#endif

namespace infinity::core::platform {

#if defined(_WIN32)

namespace {

// One argument as CommandLineToArgvW reads it back: quoted when it has a space or a quote, backslashes before a
// quote doubled.
std::wstring Quote(const std::wstring &arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

} // namespace

bool RestartSelf(const std::vector<std::string> &args) {
    wchar_t exe[MAX_PATH * 4] = {};
    if (!GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)))) return false;
    std::wstring line = Quote(exe);
    for (const std::string &a : args) line += L" " + Quote(FromUtf8(a).wstring());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        log::Error("restart: the launcher could not start again ({})", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log::Info("restart: started again");
    return true;
}

#else

bool RestartSelf(const std::vector<std::string> &args) {
    std::string exe;
    if (const char *appimage = std::getenv("APPIMAGE"); appimage && *appimage) {
        exe = appimage;
        // the AppImage's runtime sets these for the program inside; the new one sets its own
        for (const char *name : {"APPIMAGE", "APPDIR", "ARGV0", "OWD"}) unsetenv(name);
    } else {
        char path[4096] = {};
        const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
        if (n <= 0) return false;
        exe.assign(path, static_cast<size_t>(n));
        // an update renamed this one aside ("<file>.old") and put the new one in its place: start that
        for (const std::string_view tail : {std::string_view(" (deleted)"), std::string_view(".old")})
            if (exe.size() > tail.size() && exe.ends_with(tail)) exe.resize(exe.size() - tail.size());
    }
    std::vector<char *> argv{exe.data()};
    std::vector<std::string> copy = args;
    for (std::string &a : copy) argv.push_back(a.data());
    argv.push_back(nullptr);
    log::Info("restart: {}", exe);
    execv(exe.c_str(), argv.data());
    log::Error("restart: the launcher could not start again");
    return false;
}

#endif

} // namespace infinity::core::platform
