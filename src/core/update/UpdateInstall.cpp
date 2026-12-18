#include "core/update/UpdateInstall.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/system/NativeProcessLauncher.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <unistd.h>
#endif

namespace infinity::core::update {

namespace fs = std::filesystem;
using Stage = InstallProgress::Stage;

namespace {

constexpr int kWaitForLauncherMs = 120000;

fs::path Beside(const fs::path &file, const char *suffix) { return fs::path(file.native() + fs::path(suffix).native()); }

// A rename that also crosses disks (the staging is in the data folder, the launcher may be elsewhere).
bool MoveFile(const fs::path &from, const fs::path &to, std::error_code &ec) {
    fs::rename(from, to, ec);
    if (!ec) return true;
    ec.clear();
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    std::error_code gone;
    fs::remove(from, gone);
    return true;
}

std::string Utf8(const fs::path &p) { return platform::ToUtf8(p); }

} // namespace

// ---- this computer

bool NativeInstallHost::WaitForExit(int64_t pid, int timeout_ms) {
    if (pid <= 0) return true;
#if defined(_WIN32)
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process) return true; // gone already
    const DWORD r = WaitForSingleObject(process, timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms));
    CloseHandle(process);
    return r == WAIT_OBJECT_0;
#else
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        if (::kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) return true;
        // ended, but not reaped by its parent (Steam, a shell): a zombie is as good as gone
        std::ifstream stat("/proc/" + std::to_string(pid) + "/stat");
        std::string line;
        if (std::getline(stat, line)) {
            const size_t close = line.rfind(')');
            if (close != std::string::npos && close + 2 < line.size() && line[close + 2] == 'Z') return true;
        }
        if (timeout_ms >= 0 && std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
#endif
}

bool NativeInstallHost::Start(const fs::path &program, const std::vector<std::string> &args, std::string *error) {
    platform::MakeExecutable(program);
    system::ProcessSpec spec;
    spec.program = Utf8(program);
    spec.args = args;
    spec.cwd = Utf8(program.parent_path());
    system::NativeProcessLauncher launcher;
    return launcher.Start(spec, {}, error) != nullptr; // not captured: it outlives this process
}

// ---- the install

UpdateInstaller::UpdateInstaller(UpdateJob job, IInstallHost &host)
    : job_(std::move(job)), host_(host), staged_(job_.roots.data / "updates" / "staged") {}

UpdateInstaller::~UpdateInstaller() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
}

void UpdateInstaller::Start() {
    if (!worker_.joinable()) worker_ = std::thread([this] { Run(); });
}

InstallProgress UpdateInstaller::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return snapshot_;
}

template <typename F> void UpdateInstaller::Set(F &&change) {
    const std::lock_guard lock(mutex_);
    change(snapshot_);
    ++snapshot_.revision;
}

bool UpdateInstaller::Fail(const std::string &error, bool roll_back) {
    if (roll_back) RollBack();
    log::Error("updater: {}{}", error, roll_back ? " (the files were put back)" : "");
    std::error_code ec;
    fs::remove_all(staged_, ec);
    Set([&](InstallProgress &s) {
        s.failed_at = s.stage, s.stage = Stage::Failed, s.error = error, s.rolled_back = roll_back;
    });
    return false;
}

void UpdateInstaller::RollBack() {
    for (auto it = placed_.rbegin(); it != placed_.rend(); ++it) {
        std::error_code ec;
        fs::remove(it->dest, ec);
        if (!it->backup.empty()) fs::rename(it->backup, it->dest, ec);
        if (ec) log::Error("updater: {} could not be put back: {}", Utf8(it->dest), ec.message());
    }
    placed_.clear();
}

bool UpdateInstaller::Run() {
    log::Info("updater: {} -> {} ({})", job_.from_version, job_.version, Utf8(job_.package));
    Set([](InstallProgress &s) { s.stage = Stage::Waiting, s.progress = -1; });
    if (!host_.WaitForExit(job_.pid, kWaitForLauncherMs)) return Fail("the launcher did not close", false);

    std::vector<std::pair<fs::path, fs::path>> files;
    UpdateManifest manifest;
    if (!Unpack(&files, &manifest)) return false;
    if (!Replace(files)) return false;

    Set([&](InstallProgress &s) { s.stage = Stage::PostInstall, s.progress = manifest.post_install.empty() ? 1 : 0, s.detail.clear(); });
    for (size_t i = 0; i < manifest.post_install.size(); ++i) {
        const PostInstallStep &step = manifest.post_install[i];
        Set([&](InstallProgress &s) { s.detail = DescribeStep(step); });
        std::string error;
        if (!RunPostInstallStep(step, job_.roots, &error)) return Fail(error, true);
        log::Info("updater: {}", DescribeStep(step));
        Set([&](InstallProgress &s) { s.progress = static_cast<double>(i + 1) / static_cast<double>(manifest.post_install.size()); });
    }
    CleanUp();
    log::Info("updater: {} installed", job_.version);

    if (job_.relaunch) {
        Set([](InstallProgress &s) { s.stage = Stage::Starting, s.progress = -1, s.detail.clear(); });
        std::string error;
        if (!host_.Start(job_.launcher, job_.relaunch_args, &error)) return Fail("the launcher could not be started: " + error, false);
    }
    Set([](InstallProgress &s) { s.stage = Stage::Done, s.progress = 1, s.detail.clear(); });
    return true;
}

bool UpdateInstaller::Unpack(std::vector<std::pair<fs::path, fs::path>> *files, UpdateManifest *manifest) {
    Set([](InstallProgress &s) { s.stage = Stage::Unpacking, s.progress = 0; });
    std::error_code ec;
    fs::remove_all(staged_, ec);
    fs::create_directories(staged_, ec);
    if (ec) return Fail("the staging folder could not be made: " + ec.message(), false);

    if (system::SniffArchive(job_.package) == system::ArchiveFormat::Unknown) { // the program alone
        const fs::path fresh = staged_ / job_.launcher.filename();
        fs::copy_file(job_.package, fresh, fs::copy_options::overwrite_existing, ec);
        if (ec) return Fail("the new launcher could not be copied: " + ec.message(), false);
        files->emplace_back(fresh, job_.launcher);
        Set([](InstallProgress &s) { s.progress = 1; });
        return true;
    }

    std::string error;
    uint64_t total = 0;
    if (const auto entries = system::ListArchive(job_.package, &error))
        for (const auto &e : *entries) total += e.size;
    const auto result = system::ExtractArchive(
        job_.package, staged_, "",
        [&](uint64_t bytes) {
            if (total) Set([&](InstallProgress &s) { s.progress = static_cast<double>(bytes) / static_cast<double>(total); });
        },
        cancel_);
    if (!result.ok) return Fail("the package could not be unpacked: " + result.error, false);

    if (const fs::path m = staged_ / "update.json"; fs::exists(m, ec)) {
        std::ifstream in(m, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        auto parsed = ParseUpdateManifest(text.str(), &error);
        if (!parsed) return Fail(error, false);
        *manifest = std::move(*parsed);
        in.close();
        fs::remove(m, ec);
    }
    for (auto it = fs::recursive_directory_iterator(staged_, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path rel = fs::relative(it->path(), staged_, ec);
        const bool program = rel.parent_path().empty() && IsLauncherProgram(Utf8(rel));
        // the player's choices (infinity.ini): a package brings one only where there is none
        if (rel.parent_path().empty() && IsPlayerFile(Utf8(rel))) {
            std::error_code there;
            if (fs::exists(job_.roots.install / rel, there)) continue;
        }
        files->emplace_back(it->path(), program ? job_.launcher : job_.roots.install / rel);
    }
    if (ec) return Fail("the unpacked files could not be listed: " + ec.message(), false);
    if (files->empty()) return Fail("the package holds no files", false);
    return true;
}

bool UpdateInstaller::Replace(const std::vector<std::pair<fs::path, fs::path>> &files) {
    Set([](InstallProgress &s) { s.stage = Stage::Replacing, s.progress = 0; });
    for (size_t i = 0; i < files.size(); ++i) {
        const auto &[source, dest] = files[i];
        Set([&](InstallProgress &s) { s.detail = Utf8(dest.filename()); });
        std::error_code ec;
        fs::create_directories(dest.parent_path(), ec);
        // the new file beside its place first (a copy when the disks differ), then two renames in one folder
        const fs::path fresh = Beside(dest, ".new");
        fs::remove(fresh, ec);
        if (!MoveFile(source, fresh, ec)) return Fail(Utf8(dest) + " could not be written: " + ec.message(), true);
        Placed placed{dest, {}};
        if (fs::exists(fs::symlink_status(dest, ec))) {
            placed.backup = Beside(dest, ".old");
            fs::remove(placed.backup, ec);
            fs::rename(dest, placed.backup, ec);
            if (ec) {
                fs::remove(fresh, ec);
                return Fail(Utf8(dest) + " could not be moved aside (is it open?): " + ec.message(), true);
            }
        }
        fs::rename(fresh, dest, ec);
        if (ec) {
            std::error_code back;
            if (!placed.backup.empty()) fs::rename(placed.backup, dest, back);
            fs::remove(fresh, back);
            return Fail(Utf8(dest) + " could not be put in place: " + ec.message(), true);
        }
        if (dest == job_.launcher) platform::MakeExecutable(dest);
        placed_.push_back(std::move(placed));
        Set([&](InstallProgress &s) { s.progress = static_cast<double>(i + 1) / static_cast<double>(files.size()); });
    }
    return true;
}

void UpdateInstaller::CleanUp() {
    std::error_code ec;
    for (const Placed &p : placed_)
        if (!p.backup.empty()) fs::remove(p.backup, ec); // a ".old" still held goes at the launcher's next start
    placed_.clear();
    fs::remove_all(staged_, ec);
    fs::remove(job_.package, ec);
}

bool UpdateInstaller::StartLauncher(std::string *error) { return host_.Start(job_.launcher, job_.relaunch_args, error); }

} // namespace infinity::core::update
