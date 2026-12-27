#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace infinity::core::platform {

// The launcher started with the player's session: Windows, a value of HKCU's Run key (what Task Manager's "Startup apps"
// lists, where the player may switch it off too); Linux, a .desktop file in $XDG_CONFIG_HOME/autostart. What the system has is
// the truth: nothing of it is kept in the launcher's settings.
class AutoStart {
  public:
    // args: what the launcher is started with then.
    AutoStart(std::filesystem::path program, std::vector<std::string> args);

    bool On() const;
    bool Set(bool on);
    // On, but for a launcher that is gone (it was moved, or its AppImage has another name): made this one.
    void Follow();

  private:
    std::string Kept() const; // the command there is; "" none, or switched off

    std::filesystem::path program_;
    std::vector<std::string> args_;
};

// Pure (tested apart from the system).
// "C:\Infinity\infinity-launcher.exe" --tray, as CommandLineToArgvW reads it back.
std::string RunKeyCommand(const std::string &program, const std::vector<std::string> &args);
// The Exec= of a .desktop file, quoted as the Desktop Entry Specification says.
std::string DesktopExec(const std::string &program, const std::vector<std::string> &args);
std::string AutostartFile(const std::string &exec, const std::string &name);
// The program either of them starts; "" not known.
std::string ProgramOfCommand(const std::string &command);

} // namespace infinity::core::platform
