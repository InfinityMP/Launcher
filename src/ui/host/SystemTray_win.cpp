// The notification area's icon on Windows, with its menu; its balloons are what Windows 10 and later show as notifications,
// under the launcher's name and icon.
#include "ui/host/SystemTray.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cwchar>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::ui {

namespace {

constexpr UINT kFromIcon = WM_APP + 1;
constexpr UINT kOpen = 1, kQuit = 2;

std::wstring Wide(const std::string &s) { return core::platform::FromUtf8(s).wstring(); }

template <size_t N> void Fill(wchar_t (&out)[N], const std::string &text) {
    std::wstring w = Wide(text);
    if (w.size() >= N) {
        w.resize(N - 2);
        if (!w.empty() && w.back() >= 0xD800 && w.back() <= 0xDBFF) w.pop_back(); // not half a character
        w += L'\u2026';
    }
    std::wmemcpy(out, w.c_str(), w.size() + 1);
}

class WindowsTray final : public ISystemTray {
  public:
    explicit WindowsTray(const std::string &title) : title_(title) {
        restarted_ = RegisterWindowMessageW(L"TaskbarCreated"); // Explorer started again: the icon has to come back
        WNDCLASSW c{};
        c.lpfnWndProc = Procedure;
        c.hInstance = GetModuleHandleW(nullptr);
        c.lpszClassName = L"InfinityLauncherTray";
        RegisterClassW(&c);
        // a window never shown (not a message-only one: those are not told of the taskbar)
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, c.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
        if (window_) SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        icon_ = static_cast<HICON>(LoadImageW(c.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        Add();
    }
    ~WindowsTray() override {
        if (here_) {
            NOTIFYICONDATAW d = Data(0);
            Shell_NotifyIconW(NIM_DELETE, &d);
        }
        if (window_) DestroyWindow(window_);
        if (icon_) DestroyIcon(icon_);
    }

    bool Here() override {
        if (!here_ && GetTickCount64() - tried_ > 2000) Add();
        return here_;
    }
    void Words(const std::string &title, const std::string &open, const std::string &quit) override {
        title_ = title, open_ = open, quit_ = quit;
        if (!here_) return;
        NOTIFYICONDATAW d = Data(NIF_TIP | NIF_SHOWTIP);
        Fill(d.szTip, title_);
        Shell_NotifyIconW(NIM_MODIFY, &d);
    }
    Asked Take() override { return std::exchange(asked_, Asked::None); }

    bool Show(const core::system::Notification &what) override {
        if (!Here()) return false;
        NOTIFYICONDATAW d = Data(NIF_INFO);
        Fill(d.szInfoTitle, what.title);
        Fill(d.szInfo, what.body.empty() ? std::string(" ") : what.body); // without a body Windows takes it for "hide the last one"
        d.dwInfoFlags = NIIF_NONE | NIIF_RESPECT_QUIET_TIME;
        if (!Shell_NotifyIconW(NIM_MODIFY, &d)) return false;
        shown_ = what.key;
        return true;
    }
    std::string TakePressed() override { return std::exchange(pressed_, {}); }
    bool PlayerFree() const override {
        QUERY_USER_NOTIFICATION_STATE state{};
        return FAILED(SHQueryUserNotificationState(&state)) || state == QUNS_ACCEPTS_NOTIFICATIONS;
    }

  private:
    NOTIFYICONDATAW Data(UINT flags) const {
        NOTIFYICONDATAW d{};
        d.cbSize = sizeof d;
        d.hWnd = window_;
        d.uID = 1;
        d.uFlags = flags;
        return d;
    }
    void Add() {
        tried_ = GetTickCount64();
        if (!window_) return;
        NOTIFYICONDATAW d = Data(NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP);
        d.uCallbackMessage = kFromIcon;
        d.hIcon = icon_;
        Fill(d.szTip, title_);
        here_ = Shell_NotifyIconW(NIM_ADD, &d) != FALSE;
        d.uVersion = NOTIFYICON_VERSION_4;
        if (here_) Shell_NotifyIconW(NIM_SETVERSION, &d);
    }
    void Menu(int x, int y) {
        const HMENU menu = CreatePopupMenu();
        if (!menu) return;
        AppendMenuW(menu, MF_STRING, kOpen, Wide(open_).c_str());
        SetMenuDefaultItem(menu, kOpen, FALSE);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kQuit, Wide(quit_).c_str());
        SetForegroundWindow(window_); // else the menu stays when the player presses elsewhere
        const auto picked = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN), x, y, window_, nullptr);
        PostMessageW(window_, WM_NULL, 0, 0);
        DestroyMenu(menu);
        if (static_cast<UINT>(picked) == kOpen) asked_ = Asked::Open;
        if (static_cast<UINT>(picked) == kQuit) asked_ = Asked::Quit;
    }
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
        auto *tray = reinterpret_cast<WindowsTray *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (tray && message == tray->restarted_) {
            tray->Add();
            return 0;
        }
        if (tray && message == WM_CLOSE) { // taskkill, an installer: the launcher is to end, not to go into the tray
            tray->asked_ = Asked::Quit;
            return 0;
        }
        if (tray && message == kFromIcon) {
            switch (LOWORD(l)) {
            case NIN_SELECT:
            case NIN_KEYSELECT: tray->asked_ = Asked::Open; break;
            case WM_CONTEXTMENU: tray->Menu(static_cast<short>(LOWORD(w)), static_cast<short>(HIWORD(w))); break;
            case NIN_BALLOONUSERCLICK: tray->pressed_ = std::exchange(tray->shown_, {}); break;
            default: break;
            }
            return 0;
        }
        return DefWindowProcW(window, message, w, l);
    }

    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    UINT restarted_ = 0;
    ULONGLONG tried_ = 0;
    bool here_ = false;
    Asked asked_ = Asked::None;
    std::string title_, open_ = "Open", quit_ = "Quit";
    std::string shown_, pressed_; // the last notification's key, and the one pressed
};

} // namespace

std::unique_ptr<ISystemTray> MakeSystemTray(std::span<const unsigned char>, const std::string &title) { return std::make_unique<WindowsTray>(title); }

} // namespace infinity::ui
