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

const update::ReleaseAsset *FileWith(const update::Release &release, std::string_view name, std::optional<Platform> program_for) {
    const auto lower = [](std::string_view text) {
        std::string out(text);
        for (char &ch : out)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
        return out;
    };
    const std::string wanted = lower(name);
    const update::ReleaseAsset *best = nullptr;
    for (const update::ReleaseAsset &a : release.assets) {
        if (program_for && !IsProgramOf(a.name, *program_for) && !mods::HasFormat(a.name, system::ReadableArchiveFormats())) continue;
        if (lower(a.name).find(wanted) != std::string::npos && (!best || a.name.size() < best->name.size())) best = &a;
    }
    return best;
}

AppFileUpdate CompareWith(const update::Release &latest, const AppFile &file, const AppFileHere &here, Platform system) {
    AppFileUpdate out{false, update::TagVersion(here.tag)};
    const update::ReleaseAsset *asset = FileWith(latest, file.name, file.program ? std::optional(system) : std::nullopt);
    const int order = update::CompareVersions(latest.version, out.version);
    if (!here.here || !asset || order < 0) return out;
    out.other = asset->sha256.empty() || here.sha256.empty() ? order > 0 : asset->sha256 != here.sha256;
    if (!out.other) out.version = latest.version;
    return out;
}

AppFiles::AppFiles(system::IDownloader &downloader, update::LatestReleases::SourceFor releases, fs::path root, Platform system, Start start)
    : downloader_(downloader), releases_(std::move(releases)), root_(std::move(root)), system_(system), start_(std::move(start)) {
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
    if (!std::getline(in, n.repo) || !std::getline(in, n.wanted) || !std::getline(in, n.file) || !std::getline(in, n.tag) || !std::getline(in, kind)) return std::nullopt;
    std::getline(in, n.program);
    std::getline(in, n.sha256);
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
    if (!it->second || it->second->repo != f.repo || it->second->wanted != f.name) return out; // another is listed since
    const Note &n = *it->second;
    out.here = true;
    out.tag = n.tag, out.sha256 = n.sha256;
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

bool AppFiles::RunAt(const fs::path &program) {
    std::error_code ec;
    if (system_ != Platform::WindowsX64) // a mod's ZIP made on Windows does not say it may be run
        fs::permissions(program, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
    const bool ok = fs::is_regular_file(program, ec) && start_(program);
    log::Info("app files: {} {}", platform::ToUtf8(program.filename()), ok ? "started" : "did not start");
    return ok;
}

bool AppFiles::Fetch(const AppFile &f) {
    {
        std::lock_guard lock(mutex_);
        if (busy_ || queued_) return false;
        cancel_ = false;
        now_ = {AppFilesSnapshot::Phase::Checking, f.app, f.id, 0, 0, {}};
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
    std::error_code ec;
    const std::optional<Note> before = ReadNote(f);
    const auto source = releases_(f.repo);
    const std::optional<update::Release> latest = source ? source->Latest() : std::nullopt;
    if (cancel_) return "stopped";
    if (!latest) return "no release of " + f.repo;
    const update::ReleaseAsset *asset = FileWith(*latest, f.name, f.program ? std::optional(system_) : std::nullopt);
    if (!asset || system::SafeRelative(asset->name, "") != asset->name) return "no " + f.name + " in " + f.repo + " " + latest->tag;
    {
        std::lock_guard lock(mutex_);
        now_.phase = AppFilesSnapshot::Phase::Downloading, now_.total = asset->size;
    }
    const fs::path folder = Folder(f);
    fs::path coming = folder;
    coming += ".new";
    fs::remove_all(coming, ec); // of another version, maybe: never gone on with
    fs::create_directories(coming, ec);
    system::DownloadRequest get;
    ReleaseAsset at;
    at.repo = f.repo, at.tag = latest->tag, at.name = asset->name;
    get.url = at.Url();
    get.destination = coming / platform::FromUtf8(asset->name);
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

    Note now{f.repo, f.name, asset->name, latest->tag, {}, false, asset->sha256};
    now.unpacked = f.program && mods::HasFormat(asset->name, system::ReadableArchiveFormats());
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
        fs::rename(get.destination, folder / platform::FromUtf8(asset->name), ec); // over the one there
        if (ec) return fail(ec.message());
        if (before && !before->unpacked && before->file != asset->name) fs::remove(folder / platform::FromUtf8(before->file), ec); // the version before
        if (f.program && IsProgramOf(asset->name, system_)) now.program = asset->name;
    }
    if (!now.program.empty() && system_ != Platform::WindowsX64)
        fs::permissions(folder / platform::FromUtf8(now.program), fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
    std::ofstream note(NoteFile(f), std::ios::binary | std::ios::trunc);
    note << now.repo << '\n' << now.wanted << '\n' << now.file << '\n' << now.tag << '\n' << (now.unpacked ? "unpacked" : "file") << '\n' << now.program << '\n' << now.sha256 << '\n';
    note.close();
    fs::remove_all(coming, ec);
    return note.fail() ? "its note could not be written" : std::string();
}

} // namespace infinity::core::games