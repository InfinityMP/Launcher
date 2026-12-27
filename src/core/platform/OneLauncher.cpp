#include "core/platform/OneLauncher.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <system_error>
#include <thread>

#include "core/platform/Paths.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <fstream>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace infinity::core::platform {

namespace fs = std::filesystem;

#ifdef _WIN32

// A named event: it is there while the first launcher has it, and set by another one.
struct OneLauncher::Held {
    HANDLE event = nullptr;
    bool first = true;
};

OneLauncher::OneLauncher(const fs::path &data_folder) : held_(std::make_unique<Held>()) {
    std::error_code ec;
    fs::path folder = fs::weakly_canonical(data_folder, ec);
    if (ec) folder = data_folder;
    std::wstring name = folder.wstring();
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    uint64_t hash = 1469598103934665603ull;
    for (const wchar_t c : name) hash = (hash ^ static_cast<uint64_t>(c)) * 1099511628211ull;
    held_->event = CreateEventW(nullptr, FALSE, FALSE, (L"Local\\InfinityLauncher-" + std::to_wstring(hash)).c_str());
    held_->first = !held_->event || GetLastError() != ERROR_ALREADY_EXISTS; // no event: as if alone
}

OneLauncher::~OneLauncher() {
    if (held_->event) CloseHandle(held_->event);
}

bool OneLauncher::First() const { return held_->first; }

bool OneLauncher::CallTheOther() {
    AllowSetForegroundWindow(ASFW_ANY); // the player started this one: the window of the other may come to the front
    if (!SetEvent(held_->event)) return false;
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (WaitForSingleObject(held_->event, 0) == WAIT_TIMEOUT) return true; // taken
        SetEvent(held_->event);                                                // it was still set: put back
    }
    ResetEvent(held_->event);
    return false;
}

bool OneLauncher::Called() { return held_->first && held_->event && WaitForSingleObject(held_->event, 0) == WAIT_OBJECT_0; }

#else

// A lock on a file of the data folder, which the system lets go however the launcher ends; asking is another file beside it.
struct OneLauncher::Held {
    int lock = -1;
    bool first = true;
    fs::path call;
    std::chrono::steady_clock::time_point looked{};
};

OneLauncher::OneLauncher(const fs::path &data_folder) : held_(std::make_unique<Held>()) {
    std::error_code ec;
    fs::create_directories(data_folder, ec);
    held_->call = data_folder / "launcher.show";
    held_->lock = open((data_folder / "launcher.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (held_->lock >= 0 && flock(held_->lock, LOCK_EX | LOCK_NB) != 0) held_->first = errno != EWOULDBLOCK; // no locks here: as if alone
    if (held_->first) fs::remove(held_->call, ec);
}

OneLauncher::~OneLauncher() {
    if (held_->lock >= 0) close(held_->lock);
}

bool OneLauncher::First() const { return held_->first; }

bool OneLauncher::CallTheOther() {
    if (!std::ofstream(held_->call)) return false;
    std::error_code ec;
    for (int i = 0; i < 50; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!fs::exists(held_->call, ec)) return true; // taken
    }
    fs::remove(held_->call, ec);
    return false;
}

bool OneLauncher::Called() {
    const auto now = std::chrono::steady_clock::now();
    if (!held_->first || now - held_->looked < std::chrono::milliseconds(250)) return false;
    held_->looked = now;
    std::error_code ec;
    return fs::remove(held_->call, ec) && !ec;
}

#endif

} // namespace infinity::core::platform
