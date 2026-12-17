// After mkw-recomp's launcher updater (runtime/ui/launcher/launcher_update.cpp, 901b6d39 / fca3612a): GitHub's latest
// release, its asset checked against GitHub's own SHA-256, the running program renamed aside and the new one moved
// into its place in the same folder (never across disks), then the launcher started again.
#include "core/update/SelfUpdate.h"

#include <chrono>
#include <cstdlib>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace infinity::core::update {

namespace fs = std::filesystem;
using Phase = UpdateSnapshot::Phase;

namespace {

constexpr auto kEvery = std::chrono::hours(6);

fs::path Aside(const fs::path &file) { return fs::path(file.string() + ".old"); }

// The folder can take a new file (the swap renames there).
bool Writable(const fs::path &folder) {
    const fs::path probe = folder / ".infinity-update-probe";
    std::error_code ec;
    {
        FILE *f = nullptr;
#if defined(_WIN32)
        f = _wfopen(probe.c_str(), L"wb");
#else
        f = std::fopen(probe.c_str(), "wb");
#endif
        if (!f) return false;
        std::fclose(f);
    }
    fs::remove(probe, ec);
    return true;
}

} // namespace

SelfLocation FindSelf() {
    SelfLocation s;
#if defined(_WIN32)
    s.windows = true;
    wchar_t path[MAX_PATH * 4] = {};
    if (GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)))) s.file = path;
#else
    if (const char *appimage = std::getenv("APPIMAGE"); appimage && *appimage) {
        s.appimage = true, s.file = appimage;
    } else {
        char path[4096] = {};
        const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
        if (n > 0) s.file = std::string(path, static_cast<size_t>(n));
    }
    if (std::getenv("FLATPAK_ID")) s.why_not = "Flatpak updates it";
    else if (!s.appimage && (s.file.string().rfind("/usr/", 0) == 0 || s.file.string().rfind("/opt/", 0) == 0)) s.why_not = "the system's packages update it";
#endif
    if (const char *rl = std::getenv("RECOMPLAUNCHER"); rl && std::string(rl) == "1") s.why_not = "Recomp Launcher updates it";
    if (s.file.empty()) s.why_not = "its own file is not known";
    else if (s.why_not.empty() && !Writable(s.file.parent_path())) s.why_not = "its folder is read-only";
    return s;
}

void RemoveLeftover(const fs::path &file) {
    std::error_code ec;
    if (!file.empty() && fs::exists(Aside(file), ec)) fs::remove(Aside(file), ec);
}

bool SwapInPlace(const fs::path &file, const fs::path &fresh, std::string &error) {
    std::error_code ec;
    const fs::path old = Aside(file);
    fs::remove(old, ec);
#if !defined(_WIN32)
    ::chmod(fresh.c_str(), 0755);
#endif
    fs::rename(file, old, ec);
    if (ec) {
        error = "could not move the running launcher aside: " + ec.message();
        return false;
    }
    fs::rename(fresh, file, ec);
    if (ec) {
        error = "could not put the new launcher in place: " + ec.message();
        std::error_code back;
        fs::rename(old, file, back); // the old one back where it was
        return false;
    }
    return true;
}

SelfUpdater::SelfUpdater(IReleaseSource &releases, system::IDownloader &downloader, std::string current_version)
    : releases_(releases), downloader_(downloader), current_(std::move(current_version)), self_(FindSelf()) {
    RemoveLeftover(self_.file);
    worker_ = std::thread([this] { Work(); });
}

SelfUpdater::~SelfUpdater() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cancel_ = true;
    wake_.notify_all();
    worker_.join();
}

UpdateSnapshot SelfUpdater::Snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

void SelfUpdater::Install() {
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase != Phase::Available && snapshot_.phase != Phase::Failed) return;
        install_ = true;
    }
    wake_.notify_all();
}

template <typename F> void SelfUpdater::Set(F &&change) {
    std::lock_guard lock(mutex_);
    change(snapshot_);
    ++snapshot_.revision;
}

void SelfUpdater::Work() {
    for (;;) {
        Check();
        std::unique_lock lock(mutex_);
        const auto until = std::chrono::steady_clock::now() + kEvery;
        while (!stop_ && !install_ && wake_.wait_until(lock, until) != std::cv_status::timeout) {
        }
        if (stop_) return;
        if (install_) {
            install_ = false;
            lock.unlock();
            Download();
            lock.lock();
            // once it is Ready, nothing more to ask until the restart
            while (!stop_ && snapshot_.phase == Phase::Ready) wake_.wait(lock);
            if (stop_) return;
        }
    }
}

void SelfUpdater::Check() {
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase == Phase::Downloading || snapshot_.phase == Phase::Ready) return;
    }
    auto latest = releases_.Latest();
    if (!latest) return; // offline, rate-limited, or no release yet: asked again later
    const bool newer = CompareVersions(latest->version, current_) > 0;
    const ReleaseAsset *asset = LauncherAsset(*latest, self_.windows, self_.appimage);
    Set([&](UpdateSnapshot &s) {
        if (!newer) {
            s.phase = Phase::UpToDate;
            return;
        }
        s.version = latest->version, s.notes = latest->notes;
        s.phase = !self_.why_not.empty() || !asset || asset->sha256.empty() ? Phase::Unsupported : Phase::Available;
        s.error = !self_.why_not.empty() ? self_.why_not : !asset ? "the release has no file for this computer" : asset && asset->sha256.empty() ? "the release's file has no checksum" : "";
    });
    if (newer) log::Info("update: {} is out (this is {})", latest->version, current_);
    release_ = std::move(latest);
}

void SelfUpdater::Download() {
    const ReleaseAsset *asset = release_ ? LauncherAsset(*release_, self_.windows, self_.appimage) : nullptr;
    if (!asset || asset->sha256.empty()) return;
    Set([](UpdateSnapshot &s) { s.phase = Phase::Downloading, s.progress = 0, s.error.clear(); });
    // beside the program: the swap is a rename in one folder
    const fs::path fresh = fs::path(self_.file.string() + ".new");
    system::DownloadRequest request;
    request.url = asset->url;
    request.destination = fresh;
    request.expected_size = asset->size;
    request.expected_sha256 = asset->sha256;
    const auto result = downloader_.Download(
        request,
        [this](const system::DownloadProgress &p) {
            if (p.total) Set([&](UpdateSnapshot &s) { s.progress = static_cast<double>(p.received) / static_cast<double>(p.total); });
        },
        cancel_);
    std::string error;
    if (!result.Ok()) error = "the download failed: " + result.error;
    else if (!SwapInPlace(self_.file, fresh, error)) {
        std::error_code ec;
        fs::remove(fresh, ec);
    }
    if (!error.empty()) {
        log::Error("update: {}", error);
        Set([&](UpdateSnapshot &s) { s.phase = Phase::Failed, s.error = error; });
        return;
    }
    log::Info("update: {} installed; it starts at the restart", release_->version);
    Set([](UpdateSnapshot &s) { s.phase = Phase::Ready, s.progress = 1; });
}

} // namespace infinity::core::update
