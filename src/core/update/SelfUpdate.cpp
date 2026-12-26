// After mkw-recomp's launcher updater (runtime/ui/launcher/launcher_update.cpp, 901b6d39 / fca3612a): GitHub's latest
// release, its asset checked against GitHub's own SHA-256, the running program renamed aside and the new one moved
// into its place in the same folder (never across disks), then the launcher started again.
#include "core/update/SelfUpdate.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/update/UpdatePackage.h"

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

fs::path FindUpdater(const SelfLocation &self) {
    if (self.file.empty()) return {};
    fs::path candidate;
#if defined(_WIN32)
    candidate = self.file.parent_path() / "infinity-updater.exe";
#else
    const char *appdir = std::getenv("APPDIR");
    candidate = self.appimage && appdir && *appdir ? fs::path(appdir) / "usr" / "bin" / "infinity-updater"
                                                   : self.file.parent_path() / "infinity-updater";
#endif
    std::error_code ec;
    return fs::is_regular_file(candidate, ec) ? candidate : fs::path();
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

SelfUpdater::SelfUpdater(IReleaseSource &releases, system::IDownloader &downloader, std::string current_version, fs::path data_dir,
                         std::optional<SelfLocation> self)
    : releases_(releases), downloader_(downloader), current_(std::move(current_version)), data_dir_(std::move(data_dir)),
      self_(self ? std::move(*self) : FindSelf()),
      updater_(data_dir_.empty() ? fs::path() : FindUpdater(self_)) {
    RemoveLeftover(self_.file);
    if (!updater_.empty()) log::Info("update: infinity-updater at {}", platform::ToUtf8(updater_));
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
    UpdateSnapshot s = snapshot_;
    s.dismissed = !s.version.empty() && s.version == dismissed_;
    return s;
}

void SelfUpdater::Dismiss() {
    std::lock_guard lock(mutex_);
    dismissed_ = snapshot_.version;
    ++snapshot_.revision;
}

void SelfUpdater::Install() {
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase != Phase::Available && snapshot_.phase != Phase::Failed) return;
        install_ = true;
    }
    wake_.notify_all();
}

void SelfUpdater::InstallVersion(const std::string &version) {
    if (TagsFor(version).empty()) {
        Set([](UpdateSnapshot &s) { s.phase = Phase::Failed, s.error = "NOT_FOUND"; });
        return;
    }
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase == Phase::Downloading || snapshot_.phase == Phase::Ready) return;
        typed_ = version;
        install_ = true;
        snapshot_.phase = Phase::Downloading, snapshot_.progress = 0, snapshot_.error.clear();
        snapshot_.version = version;
        ++snapshot_.revision;
    }
    wake_.notify_all();
}

template <typename F> void SelfUpdater::Set(F &&change) {
    std::lock_guard lock(mutex_);
    change(snapshot_);
    ++snapshot_.revision;
}

void SelfUpdater::Work() {
    bool asked = true; // false right after a typed version was not found: its Failed stays on show until the next check
    for (;;) {
        if (asked) {
            Check();
            RestoreUpdater();
        }
        asked = true;
        std::unique_lock lock(mutex_);
        const auto until = std::chrono::steady_clock::now() + kEvery;
        while (!stop_ && !install_ && wake_.wait_until(lock, until) != std::cv_status::timeout) {
        }
        if (stop_) return;
        if (install_) {
            install_ = false;
            const std::string typed = std::exchange(typed_, std::string());
            lock.unlock();
            if (!typed.empty()) {
                // the version typed, from GitHub's pages: what is downloaded from now on
                auto found = releases_.Tagged(typed);
                const ReleaseAsset *asset = found ? LauncherAsset(*found, self_.windows, self_.appimage, CanHandOff(*found)) : nullptr;
                if (!found || !self_.why_not.empty() || !asset || asset->sha256.empty()) {
                    const std::string error = !found ? "NOT_FOUND" : !self_.why_not.empty() ? self_.why_not : !asset ? "the release has no file for this computer" : "the release's file has no checksum";
                    log::Info("update: version {} typed: {}", typed, error);
                    Set([&](UpdateSnapshot &s) { s.phase = Phase::Failed, s.error = error; });
                    asked = false;
                    continue;
                }
                log::Info("update: version {} typed; it is downloaded", found->version);
                Set([&](UpdateSnapshot &s) { s.version = found->version, s.notes = found->notes; });
                release_ = std::move(found);
            }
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
    // a release candidate goes on to the next one, and to the finished version; a finished launcher is never offered one
    const bool candidate = StageOf(current_) != Stage::Final;
    std::optional<Release> latest;
    if (!candidate) {
        latest = releases_.Latest();
    } else if (const auto all = releases_.All()) {
        for (const Release &r : *all)
            if (!latest || CompareVersions(r.version, latest->version) > 0) latest = r;
    }
    if (!latest) return; // offline, rate-limited, or no release yet: asked again later
    const bool newer = (candidate || !latest->prerelease) && CompareVersions(latest->version, current_) > 0;
    const ReleaseAsset *asset = LauncherAsset(*latest, self_.windows, self_.appimage, CanHandOff(*latest));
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

void SelfUpdater::RestoreUpdater() {
    if (data_dir_.empty() || !self_.why_not.empty() || !release_) return;
    std::error_code ec;
    if (!updater_.empty() && fs::is_regular_file(updater_, ec)) return;
    const ReleaseAsset *tool = UpdaterAsset(*release_, self_.windows);
    if (!tool || tool->sha256.empty()) return;
    // beside the program, as a release's package puts it; an AppImage's own folder is read-only: the data folder
    const fs::path place = self_.appimage ? data_dir_ / "updates" / "infinity-updater"
                                          : self_.file.parent_path() / (self_.windows ? "infinity-updater.exe" : "infinity-updater");
    log::Warning("update: infinity-updater is missing; {} {} goes to {}", tool->name, release_->version, platform::ToUtf8(place));
    fs::create_directories(place.parent_path(), ec);
    system::DownloadRequest get;
    get.url = tool->url;
    get.destination = place;
    get.expected_size = tool->size;
    get.expected_sha256 = tool->sha256;
    const auto got = downloader_.Download(get, [](const system::DownloadProgress &) {}, cancel_);
    if (!got.Ok()) {
        log::Error("update: infinity-updater could not be downloaded ({}); asked again at the next check", got.error);
        return;
    }
    platform::MakeExecutable(place);
    {
        std::lock_guard lock(mutex_);
        updater_ = place;
    }
    log::Info("update: infinity-updater is back at {}", platform::ToUtf8(place));
}

bool SelfUpdater::CanHandOff(const Release &release) const {
    if (data_dir_.empty()) return false;
    if (!updater_.empty()) return true;
    const ReleaseAsset *tool = UpdaterAsset(release, self_.windows);
    return tool && !tool->sha256.empty();
}

void SelfUpdater::Download() {
    const bool handed = release_ && CanHandOff(*release_);
    const ReleaseAsset *asset = release_ ? LauncherAsset(*release_, self_.windows, self_.appimage, handed) : nullptr;
    if (!asset || asset->sha256.empty()) return;
    Set([](UpdateSnapshot &s) { s.phase = Phase::Downloading, s.progress = 0, s.error.clear(); });
    // for infinity-updater: in the data folder, installed once the launcher ends; else beside the program, where the
    // swap is a rename in one folder
    std::error_code made;
    if (handed) fs::create_directories(data_dir_ / "updates", made);
    // a launcher downloaded alone (no infinity-updater beside it) fetches the release's own first, checked as the
    // package is; the package then puts one beside it
    if (handed && updater_.empty()) {
        const ReleaseAsset *tool = UpdaterAsset(*release_, self_.windows);
        system::DownloadRequest get;
        get.url = tool->url;
        get.destination = data_dir_ / "updates" / (self_.windows ? "infinity-updater.exe" : "infinity-updater");
        get.expected_size = tool->size;
        get.expected_sha256 = tool->sha256;
        const auto got = downloader_.Download(get, [](const system::DownloadProgress &) {}, cancel_);
        if (!got.Ok()) {
            log::Error("update: infinity-updater could not be downloaded: {}", got.error);
            Set([&](UpdateSnapshot &s) { s.phase = Phase::Failed, s.error = "the download failed: " + got.error; });
            return;
        }
        platform::MakeExecutable(get.destination);
        {
            std::lock_guard lock(mutex_);
            updater_ = get.destination;
        }
        log::Info("update: infinity-updater downloaded to {}", platform::ToUtf8(updater_));
    }
    const fs::path fresh = handed ? data_dir_ / "updates" / platform::FromUtf8(asset->name) : fs::path(self_.file.native() + fs::path(".new").native());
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
    else if (handed) {
        package_ = fresh;
        log::Info("update: {} downloaded; infinity-updater installs it when the launcher ends", release_->version);
        Set([](UpdateSnapshot &s) { s.phase = Phase::Ready, s.progress = 1; });
        return;
    } else if (!SwapInPlace(self_.file, fresh, error)) {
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


bool SelfUpdater::HandOff(bool relaunch, const std::vector<std::string> &args) {
    fs::path package, updater;
    std::string version;
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.phase != Phase::Ready || package_.empty() || updater_.empty()) return false;
        package = package_, version = snapshot_.version, updater = updater_;
    }
    // the updater runs from a copy in the data folder: the one beside the launcher (or in its AppImage, unmounted once
    // the launcher ends) is among the files it replaces
    const fs::path dir = data_dir_ / "updates";
    const fs::path copy = dir / updater.filename();
    std::error_code ec;
    if (!fs::equivalent(updater, copy, ec)) fs::copy_file(updater, copy, fs::copy_options::overwrite_existing, ec);
    else ec.clear(); // downloaded there already
    if (ec) {
        log::Error("update: infinity-updater could not be copied to {}: {}", platform::ToUtf8(copy), ec.message());
        return false;
    }
    platform::MakeExecutable(copy);
    UpdateJob job;
#if defined(_WIN32)
    job.pid = static_cast<int64_t>(GetCurrentProcessId());
#else
    job.pid = static_cast<int64_t>(getpid());
#endif
    job.package = package;
    job.launcher = self_.file;
    job.roots = {self_.file.parent_path(), data_dir_};
    job.from_version = current_, job.version = version;
    job.relaunch = relaunch;
    job.relaunch_args = args;
    const fs::path job_file = dir / "job.json";
    {
        std::ofstream out(job_file, std::ios::binary | std::ios::trunc);
        out << WriteUpdateJob(job);
        if (!out) {
            log::Error("update: the job for infinity-updater could not be written");
            return false;
        }
    }
    system::ProcessSpec spec;
    spec.program = platform::ToUtf8(copy);
    spec.args = {"--job", platform::ToUtf8(job_file)};
    spec.cwd = platform::ToUtf8(dir);
    std::string error;
    system::NativeProcessLauncher launcher;
    if (!launcher.Start(spec, {}, &error)) { // not captured: it outlives the launcher
        log::Error("update: infinity-updater did not start: {}", error);
        return false;
    }
    log::Info("update: infinity-updater installs {} once the launcher ends{}", version, relaunch ? ", then starts it" : "");
    return true;
}

} // namespace infinity::core::update