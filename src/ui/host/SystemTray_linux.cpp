// The desktop's tray on Linux through SDL (a StatusNotifierItem: KDE, the Steam Deck's desktop, GNOME with its extension), and
// its notifications through notify-send, which every desktop's notification service answers.
#include "ui/host/SystemTray.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <clocale>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/NativeProcessLauncher.h"

namespace infinity::ui {

namespace {

using Clock = std::chrono::steady_clock;

// What a program says, and its exit code; nullopt when it is not there or takes more than the milliseconds given (-1 any).
std::optional<int> Run(const char *program, std::vector<std::string> args, std::string *said, int ms) {
    core::system::ProcessSpec spec;
    spec.program = core::platform::ToUtf8(core::platform::FindOnPath(program));
    if (spec.program.empty()) return std::nullopt;
    spec.args = std::move(args);
    spec.capture_output = true;
    auto text = std::make_shared<std::pair<std::mutex, std::string>>();
    core::system::NativeProcessLauncher processes;
    std::string error;
    auto process = processes.Start(spec, [text](const std::string &line) {
        const std::lock_guard lock(text->first);
        text->second += line + "\n";
    }, &error);
    if (!process) return std::nullopt;
    const auto code = process->Wait(ms);
    if (!code) process->Stop(true);
    process.reset(); // its last lines are in
    if (said) {
        const std::lock_guard lock(text->first);
        *said = text->second;
    }
    return code;
}

// A desktop that shows such icons says so on its bus. Without it an icon could be made that nobody sees.
bool DesktopHasTray() {
    std::string said;
    const auto code = Run("dbus-send", {"--session", "--print-reply", "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus.NameHasOwner",
                                        "string:org.kde.StatusNotifierWatcher"}, &said, 1500);
    return code == 0 && said.find("boolean true") != std::string::npos;
}

// The words as they are: notification services read markup in a body.
std::string Plain(const std::string &text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

class LinuxTray final : public ISystemTray {
  public:
    LinuxTray(std::span<const unsigned char> icon, const std::string &title) : icon_(icon), title_(title) { Add(); }
    ~LinuxTray() override {
        if (tray_) SDL_DestroyTray(tray_);
    }

    bool Here() override {
        if (!tray_ && tries_ < 15 && Clock::now() - tried_ > std::chrono::seconds(2)) Add();
        return tray_ != nullptr;
    }
    void Words(const std::string &title, const std::string &open, const std::string &quit) override {
        title_ = title, open_ = open, quit_ = quit;
        if (!tray_) return;
        SDL_SetTrayTooltip(tray_, title_.c_str());
        SDL_SetTrayEntryLabel(open_entry_, open_.c_str());
        SDL_SetTrayEntryLabel(quit_entry_, quit_.c_str());
    }
    Asked Take() override { return std::exchange(asked_, Asked::None); }

    bool Show(const core::system::Notification &what) override {
        if (!notifies_) return false;
        std::thread([pressed = pressed_, what, title = title_, open = open_] {
            const std::vector<std::string> words = {"--app-name=" + title, "--icon=infinity-launcher", "--", what.title, Plain(what.body)};
            std::vector<std::string> asking = words;
            asking.insert(asking.begin(), "--action=default=" + open);
            std::string said;
            const auto code = Run("notify-send", asking, &said, -1); // until it is pressed or gone
            if (code && *code != 0) Run("notify-send", words, nullptr, 5000); // an older one has no actions
            const std::lock_guard lock(pressed->first);
            if (code == 0 && said.starts_with("default")) pressed->second = what.key;
        }).detach();
        return true;
    }
    std::string TakePressed() override {
        const std::lock_guard lock(pressed_->first);
        return std::exchange(pressed_->second, {});
    }
    // the desktop's own service keeps back what comes while the player is not to be disturbed; without notify-send nobody is told
    bool PlayerFree() const override { return notifies_; }

  private:
    void Add() {
        tried_ = Clock::now(), ++tries_;
        if (!DesktopHasTray()) return;
        SDL_Surface *picture = icon_.empty() ? nullptr : SDL_LoadPNG_IO(SDL_IOFromConstMem(icon_.data(), icon_.size()), true);
        // GTK, which SDL shows it through, takes the player's locale for the whole program: numbers in files keep their dot
        const char *was = std::setlocale(LC_ALL, nullptr);
        const std::string locale = was ? was : "C";
        tray_ = SDL_CreateTray(picture, title_.c_str());
        std::setlocale(LC_ALL, locale.c_str());
        SDL_DestroySurface(picture);
        SDL_TrayMenu *menu = tray_ ? SDL_CreateTrayMenu(tray_) : nullptr;
        if (!menu) {
            core::log::Info("tray: none here ({})", SDL_GetError());
            if (tray_) SDL_DestroyTray(tray_), tray_ = nullptr;
            return;
        }
        open_entry_ = SDL_InsertTrayEntryAt(menu, -1, open_.c_str(), SDL_TRAYENTRY_BUTTON);
        SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
        quit_entry_ = SDL_InsertTrayEntryAt(menu, -1, quit_.c_str(), SDL_TRAYENTRY_BUTTON);
        SDL_SetTrayEntryCallback(open_entry_, [](void *self, SDL_TrayEntry *) { static_cast<LinuxTray *>(self)->asked_ = Asked::Open; }, this);
        SDL_SetTrayEntryCallback(quit_entry_, [](void *self, SDL_TrayEntry *) { static_cast<LinuxTray *>(self)->asked_ = Asked::Quit; }, this);
    }

    std::span<const unsigned char> icon_;
    const bool notifies_ = !core::platform::FindOnPath("notify-send").empty();
    SDL_Tray *tray_ = nullptr;
    SDL_TrayEntry *open_entry_ = nullptr, *quit_entry_ = nullptr;
    Clock::time_point tried_{};
    int tries_ = 0;
    Asked asked_ = Asked::None;
    std::string title_, open_ = "Open", quit_ = "Quit";
    std::shared_ptr<std::pair<std::mutex, std::string>> pressed_ = std::make_shared<std::pair<std::mutex, std::string>>();
};

} // namespace

std::unique_ptr<ISystemTray> MakeSystemTray(std::span<const unsigned char> icon, const std::string &title) { return std::make_unique<LinuxTray>(icon, title); }

} // namespace infinity::ui
