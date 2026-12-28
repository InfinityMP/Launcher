#include "core/games/AppFiles.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <system_error>

#include "core/log/Log.h"
#include "core/mods/ModInstall.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr int kAttempts = 4;

bool EndsWith(std::string_view name, std::string_view end) {
    return name.size() > end.size() && std::equal(end.rbegin(), end.rend(), name.rbegin(), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? b + 32 : b); });
}

bool Again(const system::DownloadResult &r) {
    using Status = system::DownloadResult::Status;
    return r.status == Status::Network || (r.status == Status::HttpError && r.http_status >= 500);
}

} // namespace

bool IsProgramOf(std::string_view name, Platform system) { return EndsWith(name, system == Platform::WindowsX64 ? ".exe" : ".appimage"); }

std::string ProgramIn(const std::vector<system::ArchiveEntry> &entries, Platform system) {
    const auto depth = [](const system::ArchiveEntry &e) { return std::count(e.name.begin(), e.name.end(), '/'); };
    const system::ArchiveEntry *best = nullptr;
    for (const system::ArchiveEntry &e : entries) {
        if (e.folder || e.link || !IsProgramOf(e.name, system) || system::SafeRelative(e.name, "").empty()) continue;
        if (!best || depth(e) < depth(*best) || (depth(e) == depth(*best) && e.size > best->size)) best = &e;
    }
    return best ? best->name : std::string();
}

AppFiles::AppFiles(system::IDownloader &downloader, fs::path root, Platform system, Start start)
    : downloader_(downloader), root_(std::move(root)), system_(system), start_(std::move(start)) {
    worker_ = std::thread([this] { Work(); });
}

AppFiles::~AppFiles() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cancel_ = true;
    wake_.notify_all();
    worker_.join();
}

fs::path AppFiles::Folder(const AppFile &f) const { return root_ / platform::FromUtf8(f.app) / platform::FromUtf8(f.id); }
fs::path AppFiles::NoteFile(const AppFile &f) const { return root_ / platform::FromUtf8(f.app) / platform::FromUtf8(f.id + ".txt"); }

std::optional<AppFiles::Note> AppFiles::ReadNote(const AppFile &f) const {
    std::ifstream in(NoteFile(f), std::ios::binary);
    Note n;
    std::string kind;
    if (!std::getline(in, n.repo) || !std::getline(in, n.tag) || !std::getline(in, n.name) || !std::getline(in, n.sha256) || !std::getline(in, kind)) return std::nullopt;
    std::getline(in, n.program);
    n.unpacked = kind == "unpacked";
    std::error_code ec;
    return fs::is_directory(Folder(f), ec) ? std::optional(n) : std::nullopt; // its folder was deleted: it is not here
}

AppFileHere AppFiles::Here(const AppFile &f) {
    std::lock_guard lock(mutex_);
    const auto [it, fresh] = notes_.try_emplace({f.app, f.id});
    if (fresh) it->second = ReadNote(f);
    AppFileHere out;
    out.folder = Folder(f);
    if (!it->second) return out;
    const Note &n = *it->second;
    out.here = true;
    out.latest = n.repo == f.file.repo && n.tag == f.file.tag && n.name == f.file.name && n.sha256 == f.file.sha256;
    if (!n.program.empty()) out.program = out.folder / platform::FromUtf8(n.program);
    return out;
}

bool AppFiles::Run(const AppFile &f) {
    const AppFileHere here = Here(f);
    std::error_code ec;
    if (!here.program.empty() && fs::exists(here.program, ec) && start_(here.program)) {
        log::Info("app files: {} of {} started", f.id, f.app);
        return true;
    }
    log::Warning("app files: {} of {} did not start", f.id, f.app);
    std::lock_guard lock(mutex_);
    if (!fs::exists(here.program, ec)) notes_[{f.app, f.id}].reset(); // gone from its folder: it can be downloaded again
    return false;
}

bool AppFiles::Fetch(const AppFile &f) {
    {
        std::lock_guard lock(mutex_);
        if (busy_ || queued_) return false;
        cancel_ = false;
        now_ = {AppFilesSnapshot::Phase::Downloading, f.app, f.id, 0, f.file.size, {}};
        queued_ = f;
    }
    wake_.notify_all();
    return true;
}

AppFilesSnapshot AppFiles::Snapshot() const {
    std::lock_guard lock(mutex_);
    return now_;
}

void AppFiles::Wait() const {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return !busy_ && !queued_; });
}

void AppFiles::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || queued_; });
        if (stop_) return;
        const AppFile f = std::move(*queued_);
        queued_.reset(), busy_ = true;
        lock.unlock();
        const std::string error = Take(f);
        log::Info("app files: {} of {}: {}", f.id, f.app, cancel_ ? "stopped" : error.empty() ? "here" : error);
        lock.lock();
        busy_ = false;
        notes_.erase({f.app, f.id});
        now_.phase = error.empty() ? AppFilesSnapshot::Phase::Ready : AppFilesSnapshot::Phase::Failed;
        now_.error = cancel_ ? std::string() : error;
        idle_.notify_all();
    }
}

std::string AppFiles::Take(const AppFile &f) {
    const fs::path folder = Folder(f);
    fs::path coming = folder;
    coming += ".new";
    std::error_code ec;
    fs::remove_all(coming, ec); // of another version, maybe: never gone on with
    fs::create_directories(coming, ec);
    system::DownloadRequest get;
    get.url = f.file.Url();
    get.destination = coming / platform::FromUtf8(f.file.name);
    if (!f.file.sha256.empty()) get.expected_size = f.file.size, get.expected_sha256 = f.file.sha256;
    system::DownloadResult got;
    for (int attempt = 0; attempt < kAttempts && !cancel_; ++attempt) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(attempt ? 1 << attempt : 0);
        while (!cancel_ && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        got = downloader_.Download(get, [&](const system::DownloadProgress &p) {
            std::lock_guard lock(mutex_);
            now_.received = p.received;
            if (p.total) now_.total = p.total;
        }, cancel_);
        if (got.Ok() || !Again(got)) break;
    }
    const auto fail = [&](std::string why) {
        fs::remove_all(coming, ec);
        return why.empty() ? std::string("it did not come") : why;
    };
    if (cancel_ || !got.Ok()) return fail(got.error);

    Note now{f.file.repo, f.file.tag, f.file.name, f.file.sha256, {}, false};
    now.unpacked = mods::HasFormat(f.file.name, system::ReadableArchiveFormats()); // by its name: an .apk is a ZIP too, and stays whole
    const std::optional<Note> before = ReadNote(f);
    fs::create_directories(folder, ec);
    if (now.unpacked) {
        {
            std::lock_guard lock(mutex_);
            now_.phase = AppFilesSnapshot::Phase::Unpacking;
        }
        std::string error;
        const auto entries = system::ListArchive(get.destination, &error);
        if (!entries) return fail(error);
        const auto result = system::ExtractArchive(get.destination, folder, "", [](uint64_t) {}, cancel_);
        if (!result.ok) return fail(result.error);
        now.program = ProgramIn(*entries, system_);
    } else {
        fs::rename(get.destination, folder / platform::FromUtf8(f.file.name), ec); // over the one there
        if (ec) return fail(ec.message());
        if (before && !before->unpacked && before->name != f.file.name) fs::remove(folder / platform::FromUtf8(before->name), ec); // the version before
        if (IsProgramOf(f.file.name, system_)) now.program = f.file.name;
    }
    if (!now.program.empty() && system_ != Platform::WindowsX64)
        fs::permissions(folder / platform::FromUtf8(now.program), fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
    std::ofstream note(NoteFile(f), std::ios::binary | std::ios::trunc);
    note << now.repo << '\n' << now.tag << '\n' << now.name << '\n' << now.sha256 << '\n' << (now.unpacked ? "unpacked" : "file") << '\n' << now.program << '\n';
    note.close();
    fs::remove_all(coming, ec);
    return note.fail() ? "its note could not be written" : std::string();
}

} // namespace infinity::core::games