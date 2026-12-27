#include "core/platform/AutoStart.h"

#include <fstream>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace infinity::core::platform {

namespace fs = std::filesystem;

namespace {

// a release candidate beside the finished launcher starts on its own account
const char *Name() { return Candidate() ? "Infinity Launcher Preview" : "Infinity Launcher"; }

} // namespace

std::string RunKeyCommand(const std::string &program, const std::vector<std::string> &args) {
    std::string out = "\"" + program + "\""; // a file's name has no quote on Windows
    for (std::string a : args) {
        if (a.find_first_of(" \t") != std::string::npos) {
            for (size_t end = a.size(); end > 0 && a[end - 1] == '\\'; --end) a += '\\'; // before the closing quote each counts twice
            a = "\"" + a + "\"";
        }
        out += " " + a;
    }
    return out;
}

std::string DesktopExec(const std::string &program, const std::vector<std::string> &args) {
    std::string out;
    auto add = [&](const std::string &arg) {
        std::string quoted;
        for (const char c : arg) {
            // escaped inside the quotes, and that backslash once more as every string of the file; a % is a field code
            if (c == '"' || c == '`' || c == '$') quoted += "\\\\";
            else if (c == '\\') quoted += "\\\\\\";
            else if (c == '%') quoted += '%';
            quoted += c;
        }
        out += (out.empty() ? "\"" : " \"") + quoted + "\"";
    };
    add(program);
    for (const std::string &a : args) add(a);
    return out;
}

std::string AutostartFile(const std::string &exec, const std::string &name) {
    return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
}

std::string ProgramOfCommand(const std::string &command) {
    if (command.empty() || command.front() != '"') return command.substr(0, command.find(' '));
    std::string out;
    for (size_t i = 1; i < command.size() && command[i] != '"'; ++i) {
#ifndef _WIN32
        if (command.compare(i, 4, "\\\\\\\\") == 0) i += 3;      // a backslash
        else if (command.compare(i, 2, "\\\\") == 0) i += 2;     // an escaped quote, backtick or dollar
        else if (command.compare(i, 2, "%%") == 0) ++i;
#endif
        if (i < command.size()) out += command[i];
    }
    return out;
}

AutoStart::AutoStart(fs::path program, std::vector<std::string> args) : program_(std::move(program)), args_(std::move(args)) {}

bool AutoStart::On() const { return !Kept().empty(); }

void AutoStart::Follow() {
    const std::string kept = Kept();
    std::error_code ec;
    if (kept.empty() || fs::exists(FromUtf8(ProgramOfCommand(kept)), ec) || ec) return;
    if (Set(true)) log::Info("start with the system: it was for a launcher that is gone, now for {}", ToUtf8(program_));
}

#ifdef _WIN32

namespace {

constexpr const wchar_t *kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t *kApproved = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

std::wstring Wide(const std::string &s) { return FromUtf8(s).wstring(); }

} // namespace

std::string AutoStart::Kept() const {
    const std::wstring name = Wide(Name());
    // Task Manager's switch: an odd first byte is off
    BYTE state[12] = {};
    DWORD size = sizeof state;
    if (RegGetValueW(HKEY_CURRENT_USER, kApproved, name.c_str(), RRF_RT_REG_BINARY, nullptr, state, &size) == ERROR_SUCCESS && size > 0 && (state[0] & 1)) return {};
    std::wstring value(4096, L'\0');
    size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kRun, name.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS) return {};
    value.resize(size / sizeof(wchar_t));
    while (!value.empty() && value.back() == L'\0') value.pop_back();
    return ToUtf8(fs::path(value));
}

bool AutoStart::Set(bool on) {
    const std::wstring name = Wide(Name());
    LSTATUS done;
    if (on) {
        const std::wstring command = Wide(RunKeyCommand(ToUtf8(program_), args_));
        done = RegSetKeyValueW(HKEY_CURRENT_USER, kRun, name.c_str(), REG_SZ, command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        if (done == ERROR_SUCCESS) RegDeleteKeyValueW(HKEY_CURRENT_USER, kApproved, name.c_str()); // switched off there once: on again
    } else {
        done = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, name.c_str());
        if (done == ERROR_FILE_NOT_FOUND) done = ERROR_SUCCESS;
    }
    if (done != ERROR_SUCCESS) log::Warning("start with the system: the Run key could not be changed ({})", done);
    return done == ERROR_SUCCESS;
}

#else

namespace {

fs::path File() {
    fs::path config = EnvPath("XDG_CONFIG_HOME");
    if (!config.is_absolute()) {
        const fs::path home = EnvPath("HOME");
        if (home.empty()) return {};
        config = home / ".config";
    }
    return config / "autostart" / (Candidate() ? "infinity-launcher-preview.desktop" : "infinity-launcher.desktop");
}

} // namespace

std::string AutoStart::Kept() const {
    std::ifstream in(File(), std::ios::binary);
    std::string line, exec;
    while (std::getline(in, line)) {
        if (line.starts_with("Exec=")) exec = line.substr(5);
        if (line == "Hidden=true" || line == "X-GNOME-Autostart-enabled=false") return {}; // switched off by the desktop's own settings
    }
    return exec;
}

bool AutoStart::Set(bool on) {
    const fs::path file = File();
    std::error_code ec;
    if (file.empty()) return false;
    if (!on) {
        fs::remove(file, ec);
        return !ec;
    }
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << AutostartFile(DesktopExec(ToUtf8(program_), args_), Name());
    out.close();
    if (out.fail()) log::Warning("start with the system: {} could not be written", ToUtf8(file));
    return !out.fail();
}

#endif

} // namespace infinity::core::platform
