#include "core/games/SetupJob.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <vector>
#include <functional>
#include <sstream>
#include <system_error>

#include "core/config/DataLocation.h"
#include "core/games/ApprovedMods.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/InstallInspector.h"
#include "core/games/NspExtractor.h"
#include "core/games/Placeholders.h"
#include "core/games/PlayerFiles.h"
#include "core/games/RecompSupport.h"
#include "core/games/SetupEvents.h"
#include "core/log/Log.h"
#include "core/mods/ModInstall.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;
using Phase = SetupSnapshot::Phase;
using Stage = SetupSnapshot::Stage;

namespace {

// How much of the whole job each stage is, roughly by time (a build is most of it).
double Weight(Stage s) {
    switch (s) {
    case Stage::Nup: return 0.5;
    case Stage::Download: return 0.15;
    case Stage::Unpack: return 0.05;
    case Stage::Mod: return 0.02;
    case Stage::Copy: return 0.35;
    case Stage::Extract: return 0.35;
    case Stage::Build: return 0.78;
    case Stage::None: return 0;
    }
    return 0;
}

// The copy comes as NSP files, to extract before the build.
bool FromNsp(const SetupRequest &r) { return r.build && r.copy.empty() && r.game->infinity.nsp_copy && r.others.contains(kNspGame); }

} // namespace

SetupJob::SetupJob(system::IDownloader &downloader, system::IProcessLauncher &processes)
    : downloader_(downloader), processes_(processes) {}

SetupJob::~SetupJob() { Stop(); }

void SetupJob::Stop() {
    Cancel();
    if (worker_.joinable()) worker_.join();
}

bool SetupJob::Start(SetupRequest request) {
    {
        const std::lock_guard lock(mutex_);
        if (state_.phase == Phase::Running) return false;
        state_ = SetupSnapshot{};
        state_.phase = Phase::Running;
        stages_.clear();
        if (!request.nups.outputs.empty()) stages_.push_back(Stage::Nup);
        if (!request.keep_copy.empty()) stages_.push_back(Stage::Copy);
        if (request.package) stages_.push_back(Stage::Download), stages_.push_back(Stage::Unpack);
        if (request.install_mod && request.game->infinity.mod) stages_.push_back(Stage::Mod);
        if (!request.from_share.empty() && request.keep_copy.empty()) stages_.push_back(Stage::Copy);

        if (FromNsp(request)) stages_.push_back(Stage::Extract);
        if (request.build) stages_.push_back(Stage::Build);
    }
    if (worker_.joinable()) worker_.join();
    cancel_ = false;
    worker_ = std::thread([this, request = std::move(request)] { Run(request); });
    return true;
}

SetupSnapshot SetupJob::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return state_;
}

void SetupJob::Cancel() {
    cancel_ = true;
    const std::lock_guard lock(mutex_);
    if (process_) process_->Stop(true);
}

void SetupJob::Update(const std::function<void(SetupSnapshot &)> &change) {
    const std::lock_guard lock(mutex_);
    change(state_);
    ++state_.revision;
}

void SetupJob::Fail(const std::string &code, const std::string &detail) {
    log::Warning("setup: {} {}", code, detail);
    Update([&](SetupSnapshot &s) {
        s.error_code = code;
        s.error = detail;
    });
}

void SetupJob::Progress(double fraction) {
    Update([&](SetupSnapshot &s) {
        s.stage_fraction = std::clamp(fraction, 0.0, 1.0);
        double total = 0, done = 0;
        for (const Stage st : stages_) {
            total += Weight(st);
            if (st == s.stage) done += Weight(st) * s.stage_fraction;
            else if (std::find(stages_.begin(), stages_.end(), s.stage) > std::find(stages_.begin(), stages_.end(), st)) done += Weight(st);
        }
        s.overall = total > 0 ? done / total : 0;
    });
}

void SetupJob::Run(SetupRequest request) {
    log::Info("setup: {} in {}", request.game->Id(), platform::ToUtf8(request.install));
    const fs::path extracted = request.install / ".infinity-copy"; // the same disk: its setup may link the files
    const bool extracts = FromNsp(request), ok = Steps(request, extracted);
    std::error_code ec;
    if (extracts) fs::remove_all(extracted, ec); // the recomp has its own files now; the NSPs are the player's
    // told last, with nothing of it left to clear: a retry may start at once
    if (!ok) {
        Update([&](SetupSnapshot &s) { s.phase = cancel_ ? Phase::Cancelled : Phase::Failed; });
        return;
    }
    for (const fs::path &p : request.spent) fs::remove_all(p, ec);
    Update([](SetupSnapshot &s) {
        s.phase = Phase::Done;
        s.overall = 1;
        s.stage_fraction = 1;
    });
    log::Info("setup: {} ready", request.game->Id());
}

bool SetupJob::ExtractCopy(SetupRequest &request, const fs::path &extracted) {
    Update([](SetupSnapshot &s) { s.stage = Stage::Extract; });
    Progress(0);
    NspExtractor::Request what;
    for (const char *id : {kNspKeys, kNspGame, kNspUpdate})
        if (const auto it = request.others.find(id); it != request.others.end()) what.files[id] = it->second;
    what.title_id = request.game->infinity.nsp_copy->title_id;
    what.work = extracted;
    what.tools = request.tools;
    what.downloads = request.downloads;
    what.host = request.host;
    NspExtractor::Fault fault;
    const auto copy = NspExtractor(downloader_, processes_).Extract(
        what,
        [this](double fraction, const std::string &step) {
            Update([&](SetupSnapshot &s) { s.label = step; });
            Progress(fraction);
        },
        cancel_, &fault);
    Update([](SetupSnapshot &s) { s.label.clear(); });
    if (!copy) {
        Fail(fault.code, fault.detail);
        return false;
    }
    request.copy = *copy;
    return true;
}

// The bytes of what runs now, and their speed; before: those there already when it began.
void SetupJob::Bytes(uint64_t done, uint64_t total, std::chrono::steady_clock::time_point since, uint64_t before) {
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
    Update([&](SetupSnapshot &s) {
        s.received = done, s.total = total;
        s.bytes_per_second = seconds > 0.5 && done > before ? static_cast<double>(done - before) / seconds : 0;
    });
}

// The files are made and compared one after another; the player's own go only when all of them are right.
bool SetupJob::MakeNups(const NupWork &work) {
    using Step = NupProgress::Step;
    Update([](SetupSnapshot &s) { s.stage = Stage::Nup, s.label = "nup-read"; });
    Progress(0);
    std::vector<fs::path> made;
    std::error_code ec;
    const auto undo = [&] {
        for (const fs::path &file : made) fs::remove(file, ec);
        return false;
    };
    const double each = 1.0 / static_cast<double>(work.outputs.size());
    for (const NupOutput &out : work.outputs) {
        log::Info("setup: making {} of {} titles", platform::ToUtf8(out.file), out.titles.size());
        auto since = std::chrono::steady_clock::now();
        auto told = since;
        Step step = Step::Read;
        NupFault fault;
        const bool ok = MakeNup(
            out.file, out.titles,
            [&](const NupProgress &p) {
                const auto now = std::chrono::steady_clock::now();
                const bool begins = p.step != step;
                if (begins) {
                    step = p.step, since = now;
                    Update([&](SetupSnapshot &s) { s.label = step == Step::Read ? "nup-read" : step == Step::Check ? "nup-check" : work.splits ? "nup-split" : "nup-join"; });
                }
                if (step == Step::Read) return;
                if (!begins && p.done != p.total && now - told < std::chrono::milliseconds(100)) return;
                told = now;
                Bytes(p.done, p.total, since);
                const double part = p.total ? static_cast<double>(p.done) / static_cast<double>(p.total) : 1;
                Progress(each * (static_cast<double>(made.size()) + (step == Step::Check ? 0.5 : 0) + part / 2));
            },
            cancel_, &fault);
        if (!ok) {
            Fail(fault.code, fault.detail);
            return undo();
        }
        made.push_back(out.file);
    }
    if (cancel_) return Fail("cancelled", ""), undo();
    Update([](SetupSnapshot &s) { s.label = "nup-clean", s.received = s.total = 0; });
    for (const fs::path &file : work.replaced) {
        log::Info("setup: {} is in the new files, whole: removed", platform::ToUtf8(file));
        if (!fs::remove(file, ec) || ec) log::Warning("setup: {} could not be removed: {}", platform::ToUtf8(file), ec.message()); // in use, or read-only: it stays
    }
    Update([](SetupSnapshot &s) { s.label.clear(); });
    Progress(1);
    return true;
}

bool SetupJob::KeepCopy(SetupRequest &request) {
    Update([](SetupSnapshot &s) { s.stage = Stage::Copy, s.received = s.total = 0, s.bytes_per_second = 0; });
    Progress(0);
    system::TreeFailures failed;
    const fs::path kept = request.install / "game-files";
    system::RemoveTree(kept, {}, failed); // the one an earlier setup kept there
    std::string error = failed.empty() ? "" : platform::ToUtf8(failed.front().first) + ": " + failed.front().second.message();
    const auto since = std::chrono::steady_clock::now();
    if (!failed.empty() || !config::MoveWhole(request.copy, request.keep_copy, [&](const config::DataMoveProgress &p) {
            Bytes(p.done, p.total, since);
            if (p.total) Progress(static_cast<double>(p.done) / static_cast<double>(p.total));
        }, &error)) {
        Fail("disk", error);
        return false;
    }
    request.copy = request.keep_copy;
    Progress(1);
    return true;
}

// What the player picked on a share, copied whole to this disk in big sequential reads: a setup reads its files many
// times, in small pieces, which over the network takes hours. A file already there with the same size (a setup tried
// before) is not copied again; one cut short is left as .part and copied anew.
bool SetupJob::CopyFromShare(const SetupRequest &request) {
    Update([](SetupSnapshot &s) {
        s.stage = Stage::Copy;
        s.received = s.total = 0;
    });
    Progress(0);
    std::error_code ec;
    std::vector<std::pair<fs::path, fs::path>> files; // every file, from the share to here
    uint64_t total = 0;
    for (const auto &[from, to] : request.from_share) {
        if (fs::is_directory(from, ec)) {
            for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
                if (cancel_) return false;
                if (!it->is_regular_file(ec)) continue;
                const auto rel = it->path().lexically_relative(from);
                files.emplace_back(it->path(), to / rel);
                total += it->file_size(ec);
            }
        } else {
            files.emplace_back(from, to);
            total += fs::file_size(from, ec);
        }
        if (ec) {
            Fail("missing", platform::ToUtf8(from) + ": " + ec.message());
            return false;
        }
    }
    log::Info("setup: copying {} files ({} MB) from the share", files.size(), total >> 20);
    Update([&](SetupSnapshot &s) { s.total = total; });
    uint64_t done = 0;
    const auto started = std::chrono::steady_clock::now();
    uint64_t copied = 0; // this time, for the speed
    auto told = [&] {
        Bytes(done, total, started, done - copied);
        if (total) Progress(static_cast<double>(done) / static_cast<double>(total));
    };
    std::vector<char> buffer(8u << 20);
    for (const auto &[from, to] : files) {
        const uint64_t size = fs::file_size(from, ec);
        if (std::error_code e2; fs::exists(to, e2) && fs::file_size(to, e2) == size && !e2) {
            done += size;
            told();
            continue;
        }
        Update([&](SetupSnapshot &s) { s.label = platform::ToUtf8(from.filename()); });
        fs::create_directories(to.parent_path(), ec);
        fs::path part = to;
        part += ".part";
        {
            std::ifstream in(from, std::ios::binary);
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            if (!in || !out) {
                Fail(in ? "disk" : "missing", platform::ToUtf8(in ? part : from));
                return false;
            }
            while (in) {
                if (cancel_) return false;
                in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const std::streamsize got = in.gcount();
                if (got <= 0) break;
                if (!out.write(buffer.data(), got)) {
                    Fail("disk", platform::ToUtf8(part));
                    return false;
                }
                done += static_cast<uint64_t>(got), copied += static_cast<uint64_t>(got);
                told();
            }
            if (in.bad()) {
                Fail("missing", platform::ToUtf8(from) + ": the share stopped answering");
                return false;
            }
        }
        fs::rename(part, to, ec);
        if (ec) {
            Fail("disk", platform::ToUtf8(to) + ": " + ec.message());
            return false;
        }
    }
    Update([](SetupSnapshot &s) { s.label.clear(); });
    Progress(1);
    return true;
}

bool SetupJob::Steps(SetupRequest &request, const fs::path &extracted) {
    std::error_code ec;
    fs::create_directories(request.install, ec);
    if (!request.nups.outputs.empty() && !MakeNups(request.nups)) return false;
    // first: a download that fails then leaves the copy where the library says it is
    if (!request.keep_copy.empty() && !KeepCopy(request)) return false;
    if (request.package) {
        fs::path file;
        if (!Fetch(*request.package, request.downloads, &file)) return false;
        if (!UnpackPackage(request, file)) return false;
        Update([](SetupSnapshot &s) { s.package_unpacked = true; });
        fs::remove(file, ec); // unpacked: no need to keep hundreds of MB
        PointManifestAtOurs(request);
        // the system this build is for, which {exe} and {lib} follow (a mod may bring every system's program)
        for (const Package &p : request.game->infinity.packages)
            if (std::any_of(p.assets.begin(), p.assets.end(), [&](const ReleaseAsset &a) { return a.name == request.package->name; })) {
                std::ofstream(request.install / kBuildMarker, std::ios::binary | std::ios::trunc) << PlatformName(p.platform) << '\n';
                break;
            }
    }
    if (request.install_mod && request.game->infinity.mod && !InstallMod(request)) return false;
    if (!request.from_share.empty() && !CopyFromShare(request)) return false;
    if (FromNsp(request) && !ExtractCopy(request, extracted)) return false;
    return !request.build || Build(request);
}

bool SetupJob::Fetch(const ReleaseAsset &asset, const fs::path &dir, fs::path *file) {
    Update([](SetupSnapshot &s) { s.stage = Stage::Download, s.received = s.total = 0, s.bytes_per_second = 0; });
    Progress(0);
    *file = dir / asset.name;
    system::DownloadRequest req;
    req.url = asset.Url();
    req.destination = *file;
    req.expected_size = asset.size;
    req.expected_sha256 = asset.sha256;
    const auto result = downloader_.Download(
        req,
        [this](const system::DownloadProgress &p) {
            Update([&](SetupSnapshot &s) {
                s.received = p.received;
                s.total = p.total;
                s.bytes_per_second = p.bytes_per_second;
            });
            if (p.total) Progress(static_cast<double>(p.received) / static_cast<double>(p.total));
        },
        cancel_);
    if (result.Ok()) return true;
    using S = system::DownloadResult::Status;
    const std::string code = result.status == S::HashMismatch || result.status == S::SizeMismatch ? "hash"
                             : result.status == S::Disk                                          ? "disk"
                                                                                                  : "download";
    Fail(code, asset.name + ": " + result.error);
    return false;
}

// The folder's recomplauncher.json names the build it now holds: one from another repository (upstream's, left by
// Recomp Launcher) or none is replaced by Infinity's, so Recomp Launcher and Infinity both see Infinity's fork there.
void SetupJob::PointManifestAtOurs(const SetupRequest &request) {
    const fs::path file = request.install / "recomplauncher.json";
    std::string error;
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    in.close();
    if (const auto own = ParseRecompManifest(text.str(), &error); own) {
        const auto &accepted = request.game->infinity.accepted_repos;
        if (std::any_of(accepted.begin(), accepted.end(), [&](const std::string &r) { return SameRepo(r, own->repo); })) return; // the package's own
    }
    if (request.game->manifest_json.empty()) return;
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << request.game->manifest_json;
    if (out) log::Info("setup: {} names {} now", platform::ToUtf8(file), request.game->manifest.repo);
    else log::Warning("setup: {} could not be written", platform::ToUtf8(file));
}

bool SetupJob::UnpackPackage(const SetupRequest &request, const fs::path &file) {
    Update([](SetupSnapshot &s) { s.stage = Stage::Unpack; });
    Progress(0);
    const ReleaseAsset &asset = *request.package;
    // a package goes over the install that is there: its files change, what is the player's stays
    const std::vector<fs::path> keep = PlayerFiles(InspectInstall(*request.game, request.install, request.paths));
    Update([](SetupSnapshot &s) { s.package_begun = true; });
    [[maybe_unused]] auto keeps = [&](const fs::path &p) { return std::any_of(keep.begin(), keep.end(), [&](const fs::path &k) { return system::PathWithin(p, k); }); };
    if (asset.kind == AssetKind::Archive) {
        const auto r = system::ExtractArchive(
            file, request.install, asset.strip,
            [this, &asset](uint64_t bytes) { Progress(static_cast<double>(bytes) / static_cast<double>(std::max<uint64_t>(asset.size * 2, 1))); },
            cancel_, keeps);
        if (!r.ok) Fail("unpack", r.error);
        return r.ok;
    }
#if defined(_WIN32)
    Fail("unpack", "an AppImage on Windows");
    return false;
#else
    // an AppImage unpacks itself (no FUSE needed); its folder then works like the Windows zip
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_exec | fs::perms::group_exec, fs::perm_options::add, ec);
    const fs::path work = request.install / ".infinity-unpack";
    fs::remove_all(work, ec);
    fs::create_directories(work, ec);
    system::ProcessSpec spec;
    spec.program = platform::ToUtf8(file);
    spec.args = {"--appimage-extract"};
    spec.cwd = platform::ToUtf8(work);
    spec.capture_output = true;
    std::string error;
    auto p = processes_.Start(spec, {}, &error);
    const auto code = p ? p->Wait(-1) : std::nullopt;
    const fs::path root = work / "squashfs-root";
    if (!code || *code != 0 || !fs::is_directory(root, ec)) {
        Fail("unpack", error.empty() ? "the AppImage did not unpack" : error);
        return false;
    }
    if (!system::MergeTree(root, request.install, keep, &error)) {
        Fail("unpack", error);
        return false;
    }
    fs::remove_all(work, ec);
    Progress(1);
    return true;
#endif
}

bool SetupJob::InstallMod(const SetupRequest &request) {
    const ModSpec &mod = *request.game->infinity.mod;
    const bool ours = OwnMod(mod);
    Update([](SetupSnapshot &s) { s.stage = Stage::Mod; });
    Progress(0);
    if (!ours && !request.mod) { // never what the library pins of another author's
        Fail("hash", mod.name + ": no approved file");
        return false;
    }
    const ReleaseAsset &asset = request.mod ? *request.mod : mod.asset;
    const fs::path file = request.downloads / asset.name;
    system::DownloadRequest req;
    req.url = asset.Url();
    req.destination = file;
    req.expected_size = asset.size;
    req.expected_sha256 = asset.sha256;
    const auto got = downloader_.Download(req, {}, cancel_);
    if (!got.Ok()) {
        using S = system::DownloadResult::Status;
        Fail(got.status == S::HashMismatch || got.status == S::SizeMismatch ? "hash" : got.status == S::Disk ? "disk" : "download", asset.name + ": " + got.error);
        return false;
    }
    Progress(0.5);
    // a fresh copy replaces the old one, but for the files the mod keeps and its online settings when they are in it
    const Placeholders places(request.install, request.paths);
    const fs::path mods_dir = places.Mods(request.game->infinity.ModsDir());
    std::vector<std::string> keep;
    if (mod.online && !mod.online->settings.empty()) {
        const fs::path rel = places.Path(mod.online->settings).lexically_relative(mods_dir / platform::FromUtf8(mod.id));
        if (!rel.empty() && *rel.begin() != "..") keep.push_back(platform::ToUtf8(rel));
    }
    std::string error;
    if (ours) // the player is back from another mod: the copy put away then is the one brought up to date
        if (const InstallFacts facts = InspectInstall(*request.game, request.install, request.paths); !facts.mod_installed) {
            std::error_code ec;
            const fs::path away = AwayFolder(facts), place = mods_dir / platform::FromUtf8(mod.id);
            if (fs::is_directory(away, ec) && !config::MoveWhole(away, place, {}, &error)) {
                Fail("unpack", error);
                return false;
            }
        }
    mods::ApprovedCopy approved{kApprovedMarker, ApprovedRecordText({asset.sha256, update::TagVersion(asset.tag)}), {}};
    if (!ours && request.mod_taken_back) { // whatever becomes of the new one, that copy is not left in its place
        const InstallFacts facts = InspectInstall(*request.game, request.install, request.paths);
        if (facts.mod_installed && !PutModAway(facts, &error)) {
            Fail("unpack", error);
            return false;
        }
        approved.taken_back = AwayFolder(facts);
    }
    if (!mods::InstallModFolder(file, mods_dir, mod.id, std::move(keep), cancel_, &error, ours ? nullptr : &approved)) {
        Fail("unpack", error);
        return false;
    }
    std::error_code ec;
    fs::remove(file, ec);
    log::Info("setup: {} {} installed in {}", mod.name, asset.name, platform::ToUtf8(mods_dir));
    Update([](SetupSnapshot &s) { s.mod_installed = true; });
    Progress(1);
    return true;
}

bool SetupJob::Build(const SetupRequest &request) {
    Update([](SetupSnapshot &s) { s.stage = Stage::Build; });
    Progress(0);
    const InstallFacts facts = InspectInstall(*request.game, request.install, request.paths);
    std::string error;
    const bool in_place = request.in_place && request.game->infinity.in_place;
    auto spec = BuildPrepareCommand(facts, request.copy, request.others, request.jobs, in_place, &error, request.choices);
    if (!spec) {
        Fail("missing", error);
        return false;
    }
    if (request.runner) *spec = request.runner->Wrap(*spec, request.prefix);

    auto parser = MakeSetupProtocolParser(in_place ? request.game->infinity.in_place->protocol : request.game->infinity.protocol);
    std::mutex parse_mutex; // lines come on the reader thread
    int steps = in_place ? request.game->infinity.in_place->steps : 0, step = 0;
    std::string wrong_input;
    bool began = false;
    auto on_line = [&](const std::string &line) {
        const std::lock_guard lock(parse_mutex);
        Update([&](SetupSnapshot &s) {
            s.tail.push_back(line);
            if (s.tail.size() > 10) s.tail.erase(s.tail.begin());
        });
        const auto event = parser->Parse(line);
        if (!event) return;
        began = true;
        using Kind = SetupEvent::Kind;
        switch (event->kind) {
        case Kind::Steps: steps = event->count; break;
        case Kind::Step:
        case Kind::Skip:
            ++step;
            Update([&](SetupSnapshot &s) { s.label = event->step; });
            if (steps) Progress(static_cast<double>(step - (event->kind == Kind::Step ? 1 : 0)) / steps);
            break;
        case Kind::Progress:
            if (!event->label.empty()) Update([&](SetupSnapshot &s) { s.label = event->label; });
            if (event->whole) Progress(event->fraction);
            else if (steps) Progress((std::max(step - 1, 0) + event->fraction) / steps);
            break;
        case Kind::Info:
            break;
        case Kind::Done: Progress(1); break;
        case Kind::Error:
            if (event->code == "wrong-input") wrong_input = event->label.empty() ? event->step : event->label;
            Update([&](SetupSnapshot &s) {
                if (s.error.empty()) s.error = event->label;
            });
            break;
        }
    };
    log::Info("setup: running {}", spec->program);
    auto process = processes_.Start(*spec, on_line, &error);
    if (!process) {
        Fail("missing", error);
        return false;
    }
    system::IProcess *running = process.get();
    {
        const std::lock_guard lock(mutex_);
        process_ = std::move(process);
    }
    if (cancel_) running->Stop(true);
    const auto code = running->Wait(-1);
    std::unique_ptr<system::IProcess> finished;
    {
        const std::lock_guard lock(mutex_);
        finished = std::move(process_);
    }
    finished.reset(); // joins the reader: every line has been parsed
    if (cancel_) {
        Fail("cancelled", "");
        return false;
    }
    if (!wrong_input.empty()) {
        Fail("wrong-input", wrong_input);
        return false;
    }
    const auto set_up = [&] { return InspectInstall(*request.game, request.install, request.paths).set_up; };
    if (request.check && !began && code && *code != 0 && set_up()) { // it takes the player's files each time (FriendsOfDuty's)
        log::Info("setup: {} ended with code {} before its first step, without the player's files: the game stays as it is", request.game->Id(), *code);
        return true;
    }
    if (!code || *code != 0) {
        const SetupSnapshot now = Snapshot();
        for (const std::string &line : now.tail) log::Info("setup said: {}", line); // why, for whoever looks into it
        // no error said in the protocol: its last words (MK8-online prints "MK8-online: <why>" on stderr)
        std::string error_text = now.error;
        if (error_text.empty()) {
            error_text = "the setup ended with code " + std::to_string(code.value_or(-1));
            for (auto it = now.tail.rbegin(); it != now.tail.rend(); ++it)
                if (it->find_first_not_of(" \t\r\n") != std::string::npos) {
                    error_text += ": " + *it;
                    break;
                }
        }
        Fail("build", error_text);
        return false;
    }
    if (!set_up()) {
        Fail("build", "the setup ended but the game is not there");
        return false;
    }
    return true;
}
} // namespace infinity::core::games
