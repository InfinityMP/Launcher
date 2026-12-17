#include "core/mods/ModJob.h"

#include <chrono>
#include <fstream>
#include <system_error>

#include "core/log/Log.h"
#include "core/mods/ModArchive.h"
#include "core/platform/Paths.h"
#include "core/system/Md5.h"

namespace infinity::core::mods {

namespace fs = std::filesystem;
namespace log = core::log;
using Phase = ModJobSnapshot::Phase;

namespace {

// What a failed install leaves for a retry: the same archive, another of its mods or replacing the one there.
bool Retryable(const InstallOutcome &o) { return o.error == "variants" || o.error == "exists"; }

bool Downloaded(const fs::path &file, const RemoteArchive &remote) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return false;
    if (remote.size && fs::file_size(file, ec) != remote.size) return false;
    return remote.md5.empty() || system::Md5File(file) == remote.md5;
}

} // namespace

ModJob::ModJob(system::IDownloader &downloader) : downloader_(downloader) {}

ModJob::~ModJob() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
}

bool ModJob::Start(ModJobRequest request) {
    {
        std::lock_guard lock(mutex_);
        if (state_.Busy() || !request.installer) return false;
        state_ = ModJobSnapshot();
        state_.phase = request.download ? Phase::Downloading : Phase::Installing;
        state_.label = request.label;
        last_ = request;
    }
    if (worker_.joinable()) worker_.join();
    cancel_ = false;
    worker_ = std::thread([this, r = std::move(request)]() mutable { Run(std::move(r)); });
    return true;
}

ModJobSnapshot ModJob::Snapshot() const {
    std::lock_guard lock(mutex_);
    return state_;
}

std::optional<ModJobRequest> ModJob::Last() const {
    std::lock_guard lock(mutex_);
    return last_;
}

void ModJob::Cancel() { cancel_ = true; }

void ModJob::Clear() {
    std::lock_guard lock(mutex_);
    if (state_.Busy()) return;
    if (last_ && last_->download) {
        std::error_code ec;
        fs::remove(last_->archive, ec);
    }
    state_ = ModJobSnapshot();
    last_.reset();
}

void ModJob::Set(Phase phase, double progress) {
    std::lock_guard lock(mutex_);
    state_.phase = phase;
    state_.progress = progress;
}

void ModJob::Run(ModJobRequest request) {
    auto finish = [&](InstallOutcome outcome) {
        // a download is kept only for a retry of the same archive
        if (request.download && !outcome.ok && !Retryable(outcome)) {
            std::error_code ec;
            fs::remove(request.archive, ec);
        }
        if (!outcome.ok) log::Warning("mods: {} not installed: {} {}", request.label, outcome.error, outcome.detail);
        std::lock_guard lock(mutex_);
        state_.phase = outcome.ok ? Phase::Done : Phase::Failed;
        state_.outcome = std::move(outcome);
    };
    auto failed = [](std::string error, std::string detail = {}) {
        InstallOutcome o;
        o.error = std::move(error);
        o.detail = std::move(detail);
        return o;
    };

    if (request.download && !Downloaded(request.archive, *request.download)) {
        system::DownloadRequest d;
        d.url = request.download->url;
        d.destination = request.archive;
        d.expected_size = request.download->size;
        const auto got = downloader_.Download(d, [this](const system::DownloadProgress &p) {
            std::lock_guard lock(mutex_);
            state_.received = p.received, state_.total = p.total;
            state_.progress = p.total ? static_cast<double>(p.received) / static_cast<double>(p.total) : 0;
        }, cancel_);
        using S = system::DownloadResult::Status;
        if (!got.Ok()) {
            finish(failed(got.status == S::Cancelled ? "cancelled" : got.status == S::SizeMismatch ? "size" : "network", got.error));
            return;
        }
        if (!request.download->md5.empty() && system::Md5File(request.archive) != request.download->md5) {
            finish(failed("checksum", "MD5 differs from the site's"));
            return;
        }
    }
    if (cancel_) {
        finish(failed("cancelled"));
        return;
    }
    Set(Phase::Installing, 0);
    InstallOutcome outcome = request.installer->Install(request.archive, request.options, [this](double f) {
        std::lock_guard lock(mutex_);
        state_.progress = f;
    }, cancel_);
    if (outcome.ok) {
        if (request.origin && request.store) {
            ModOrigin origin = *request.origin;
            origin.installed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            const fs::path dir = request.store->Folder() / platform::FromUtf8(outcome.folder) / ".gamebanana";
            std::error_code ec;
            fs::create_directories(dir, ec);
            std::ofstream(dir / "info.json", std::ios::binary | std::ios::trunc) << WriteOrigin(origin);
        }
        std::string error;
        if (request.store && request.store->CanSwitch() && !request.store->SetEnabled(outcome.folder, true, &error))
            log::Warning("mods: {} not switched on: {}", outcome.folder, error);
        if (request.download) {
            std::error_code ec;
            fs::remove(request.archive, ec);
        }
    }
    finish(std::move(outcome));
}

std::optional<ModStoreSpec> StoreSpecOf(const games::InstallFacts &facts) {
    if (!facts.game || !facts.game->infinity.mods || !facts.installed) return std::nullopt;
    const games::ModLoading &loading = *facts.game->infinity.mods;
    ModStoreSpec spec;
    spec.mods_dir = facts.ModsDir();
    if (!loading.list_file.empty()) {
        spec.list_file = facts.Places().Path(loading.list_file);
        spec.list_section = loading.list_section;
        spec.list_key = loading.list_key;
    }
    spec.markers = loading.markers;
    if (const auto &ours = facts.game->infinity.mod) spec.ours_id = ours->id, spec.ours_name = ours->name;
    return spec;
}

std::optional<GameMods> ModManager::For(const games::InstallFacts &facts) {
    auto spec = StoreSpecOf(facts);
    if (!spec) return std::nullopt;
    const games::ModLoading &loading = *facts.game->infinity.mods;
    GameMods mods;
    mods.store = std::make_shared<FolderModStore>(*spec);
    if (loading.importer) mods.installer = std::make_shared<ImporterInstaller>(*loading.importer, facts.Places(), *spec, processes_);
    else mods.installer = std::make_shared<UnzipInstaller>(*spec);
    mods.gamebanana = loading.gamebanana;
    return mods;
}

fs::path ModManager::DownloadPath(const std::string &file_name) const {
    std::string name = CleanFolderName(file_name.substr(0, file_name.rfind('.')));
    const size_t dot = file_name.rfind('.');
    std::string ext = dot == std::string::npos ? std::string() : file_name.substr(dot);
    if (ext.size() > 8 || ext.find_first_of("/\\:") != std::string::npos) ext.clear();
    if (name.empty()) name = "mod";
    return downloads_ / platform::FromUtf8(name + ext);
}

} // namespace infinity::core::mods
