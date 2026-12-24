#include "core/games/ApprovedMods.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <system_error>

#include "core/config/DataLocation.h"
#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/mods/ModInstall.h"
#include "core/online/Endpoints.h"
#include "core/online/Untrusted.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/system/HttpStream.h"

extern "C" {
#include "updater/upd_crypto.h"
}

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxBytes = 4 * 1024 * 1024;               // the list's own limit
constexpr uint64_t kMaxFile = 4ull * 1024 * 1024 * 1024;    // and a file's
constexpr std::chrono::seconds kFresh = std::chrono::minutes(10), kRetry = std::chrono::minutes(1);

// Letters, digits and `more`, at most `most` of them, and at least one: nothing else gets into an address, a path or what
// the seal signs.
bool Plain(std::string_view text, std::string_view more, size_t most) {
    return !text.empty() && text.size() <= most && std::all_of(text.begin(), text.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || more.find(c) != std::string_view::npos;
    });
}

bool IsHash(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

bool IsRepo(std::string_view text) {
    const size_t slash = text.find('/');
    return slash != std::string_view::npos && Plain(text.substr(0, slash), "-", 64) && Plain(text.substr(slash + 1), "-._", 100) &&
           text[slash + 1] != '.';
}

std::optional<ApprovedBuild> ReadBuild(yyjson_val *v) {
    ApprovedBuild b;
    b.app = json::Str(v, "app"), b.version = json::Str(v, "version"), b.repo = json::Str(v, "repo"), b.tag = json::Str(v, "tag");
    if (!Plain(b.app, "", 24) || !Plain(b.version, "-.", 64) || !IsRepo(b.repo)) return std::nullopt;
    if (b.tag != b.version && b.tag != "v" + b.version) return std::nullopt;
    yyjson_val *files = json::Get(v, "files"), *file;
    if (!yyjson_is_arr(files)) return std::nullopt;
    size_t i, n;
    yyjson_arr_foreach(files, i, n, file) {
        const auto system = ParsePlatform(json::Str(file, "system"));
        if (!system) return std::nullopt; // the seal is about all of them
        ApprovedFile f{*system, json::Str(file, "name"), json::U64(file, "size"), json::Str(file, "sha256")};
        if (!Plain(f.name, "-._", 200) || f.name.front() == '.' || !f.size || f.size > kMaxFile || !IsHash(f.sha256)) return std::nullopt;
        b.files.push_back(std::move(f));
    }
    if (b.files.empty()) return std::nullopt;
    return b;
}

std::optional<TakenBack> ReadTakenBack(yyjson_val *v, bool paused) {
    TakenBack t;
    t.app = json::Str(v, "app"), t.paused = paused;
    t.reason = online::CleanText(json::Str(v, "reason"), 300);
    if (!Plain(t.app, "", 24)) return std::nullopt;
    const std::string scope = json::Str(v, "scope");
    if (scope == "app") return t;
    if (scope != "version") return std::nullopt;
    for (std::string &hash : json::Strings(v, "sha256"))
        if (IsHash(hash)) t.sha256.push_back(std::move(hash));
    if (t.sha256.empty()) return std::nullopt; // an empty list would mean every one
    return t;
}

fs::path ModFolder(const InstallFacts &facts) { return facts.ModsDir() / platform::FromUtf8(facts.game->infinity.mod->id); }

} // namespace

const ApprovedBuild *ApprovedList::Of(std::string_view app) const {
    for (const ApprovedBuild &b : builds)
        if (b.app == app) return &b;
    return nullptr;
}

const TakenBack *ApprovedList::About(std::string_view app, std::string_view sha256) const {
    for (const TakenBack &t : taken_back) {
        // a file taken back is so whichever app it came with; an app's pause is that app's alone
        if (t.sha256.empty() ? t.app == app : std::find(t.sha256.begin(), t.sha256.end(), sha256) != t.sha256.end()) return &t;
    }
    return nullptr;
}

std::string SealText(const ApprovedBuild &build) {
    std::vector<std::string> lines;
    for (const ApprovedFile &f : build.files) lines.push_back(f.sha256 + "  " + std::to_string(f.size) + "  " + std::string(PlatformName(f.system)) + "\n");
    std::sort(lines.begin(), lines.end());
    std::string text = "infinity seal 1\npc\n" + build.app + "\n" + build.version + "\n";
    for (const std::string &line : lines) text += line;
    return text;
}

bool Sealed(const ApprovedBuild &build, const std::string &seal, const std::vector<std::string> &keys) {
    uint8_t sig[64], key[32];
    if (upd_b64url_decode(seal.c_str(), sig, sizeof sig) != sizeof sig) return false;
    const std::string text = SealText(build);
    return std::any_of(keys.begin(), keys.end(), [&](const std::string &k) {
        return upd_b64url_decode(k.c_str(), key, sizeof key) == sizeof key && upd_ed25519_verify(key, text.data(), text.size(), sig);
    });
}

const std::vector<std::string> &SealKeys() {
    // The public half of the key Infinity's owner approves with. Its other half is on their computer alone. Until it is
    // made there is none here, and no other author's mod is installed.
    static const std::vector<std::string> keys = {};
    return keys;
}

std::optional<ApprovedList> ParseApprovedList(std::string_view text, const std::vector<std::string> &keys) {
    const json::Doc doc(text);
    yyjson_val *entries = json::Get(doc.Root(), "builds"), *v;
    if (json::U64(doc.Root(), "format") != 1 || json::Str(doc.Root(), "platform") != "pc" || !yyjson_is_arr(entries)) return std::nullopt;
    ApprovedList list;
    size_t i, n;
    yyjson_arr_foreach(entries, i, n, v) {
        const std::string state = json::Str(v, "state");
        if (state == "withdrawn" || state == "paused") {
            if (auto t = ReadTakenBack(v, state == "paused")) list.taken_back.push_back(std::move(*t));
        } else if (state == "ok") {
            auto b = ReadBuild(v);
            if (b && Sealed(*b, json::Str(v, "seal"), keys)) list.builds.push_back(std::move(*b));
            else log::Info("approved mods: an entry left out ({})", b ? b->app + " " + b->version + " has no good seal" : "not understood");
        }
    }
    return list;
}

std::optional<ReleaseAsset> ApprovedAsset(const ModSpec &mod, const ApprovedList &list, Platform system) {
    const ApprovedBuild *build = mod.app.empty() ? nullptr : list.Of(mod.app);
    if (!build) return std::nullopt;
    for (const ApprovedFile &f : build->files) {
        if (f.system != system || !mods::HasFormat(f.name, system::ReadableArchiveFormats())) continue;
        if (list.About(build->app, f.sha256)) return std::nullopt; // the list says both: the safe one
        ReleaseAsset out;
        out.repo = build->repo, out.tag = build->tag, out.name = f.name, out.size = f.size, out.sha256 = f.sha256;
        return out;
    }
    return std::nullopt;
}

bool TakesApproved(const InstallFacts &facts, bool taken_back, const ReleaseAsset &approved) {
    if (!facts.mod_installed) return true;
    if (facts.mod_sha256.empty() || facts.mod_sha256 == approved.sha256) return false;
    return taken_back || update::CompareVersions(update::TagVersion(approved.tag), facts.mod_version) > 0;
}

std::optional<ApprovedRecord> ReadApprovedRecord(const fs::path &mod_dir) {
    std::ifstream in(mod_dir / kApprovedMarker, std::ios::binary);
    ApprovedRecord r;
    if (!std::getline(in, r.sha256) || !std::getline(in, r.version) || !IsHash(r.sha256)) return std::nullopt;
    return r;
}

bool WriteApprovedRecord(const fs::path &mod_dir, const ApprovedRecord &record) {
    std::ofstream out(mod_dir / kApprovedMarker, std::ios::binary | std::ios::trunc);
    out << record.sha256 << '\n' << record.version << '\n';
    out.close();
    return !out.fail();
}

fs::path AwayFolder(const InstallFacts &facts) { return facts.install / ".infinity-away" / platform::FromUtf8(facts.game->infinity.mod->id); }

bool PutModAway(const InstallFacts &facts, std::string *error) {
    const fs::path away = AwayFolder(facts);
    std::error_code ec;
    fs::remove_all(away, ec); // one taken back before
    return config::MoveWhole(ModFolder(facts), away, {}, error);
}

void BringModBack(const InstallFacts &facts) {
    const fs::path away = AwayFolder(facts), place = ModFolder(facts);
    std::error_code ec;
    if (!fs::is_directory(away, ec) || fs::exists(place, ec)) return;
    std::string error;
    if (!config::MoveWhole(away, place, {}, &error)) log::Warning("mods: {} stays away ({})", platform::ToUtf8(away), error);
}

ApprovedMods::ApprovedMods(Fetch fetch, std::vector<std::string> keys) : fetch_(std::move(fetch)), keys_(std::move(keys)) {
    worker_ = std::thread([this] { Work(); });
}

ApprovedMods::~ApprovedMods() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void ApprovedMods::Ask(bool again) {
    {
        std::lock_guard lock(mutex_);
        if (now_.phase == update::AskPhase::Checking || (!again && std::chrono::steady_clock::now() < next_)) return;
        now_.phase = update::AskPhase::Checking;
    }
    wake_.notify_all();
}

ApprovedSnapshot ApprovedMods::Snapshot() const {
    std::lock_guard lock(mutex_);
    return now_;
}

void ApprovedMods::Wait(std::chrono::milliseconds most) const {
    std::unique_lock lock(mutex_);
    answered_.wait_for(lock, most, [&] { return now_.phase != update::AskPhase::Checking; });
}

void ApprovedMods::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || now_.phase == update::AskPhase::Checking; });
        if (stop_) return;
        lock.unlock();
        const auto text = fetch_();
        auto list = text ? ParseApprovedList(*text, keys_) : std::nullopt;
        if (list) log::Info("approved mods: {} approved, {} taken back", list->builds.size(), list->taken_back.size());
        else log::Info("approved mods: {}", text ? "the answer is not a list" : "the list did not come");
        lock.lock();
        now_.phase = list ? update::AskPhase::Known : update::AskPhase::Failed; // the last list stays
        if (list) now_.list = std::make_shared<const ApprovedList>(std::move(*list));
        next_ = std::chrono::steady_clock::now() + (now_.phase == update::AskPhase::Known ? kFresh : kRetry);
        answered_.notify_all();
    }
}

std::string ApproverIdentity() {
    const char *test = std::getenv("INFINITY_IDENTITY");
    return test && *test ? online::NormalizeServiceUrl(test) : std::string(online::kOfficialIdentity);
}

std::optional<std::string> FetchApproved(const std::string &identity) {
    std::string body;
    int status = 0;
    system::HttpStreamHandlers h;
    h.allow_http = identity.starts_with("http://"); // a test server's
    h.patience = 10;
    h.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= kMaxBytes;
    };
    h.on_data = [&](const char *data, size_t size) {
        if (body.size() + size > kMaxBytes) return false;
        body.append(data, size);
        return true;
    };
    const auto r = system::HttpGetStream(identity + "/identity/v1/builds/pc", 0, h);
    if (status != 200 || r.aborted || !r.error.empty()) return std::nullopt;
    return body;
}

} // namespace infinity::core::games
