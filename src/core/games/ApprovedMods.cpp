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

// An app's id on the network: 3 to 24 of a-z 0-9.
bool IsApp(std::string_view text) {
    return text.size() >= 3 && Plain(text, "", 24) && std::none_of(text.begin(), text.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

bool IsRepo(std::string_view text) {
    const size_t slash = text.find('/');
    return slash != std::string_view::npos && Plain(text.substr(0, slash), "-", 64) && Plain(text.substr(slash + 1), "-._", 100) &&
           text[slash + 1] != '.';
}

std::optional<ApprovedBuild> ReadBuild(yyjson_val *v) {
    ApprovedBuild b;
    b.app = json::Str(v, "app"), b.version = json::Str(v, "version"), b.repo = json::Str(v, "repo"), b.tag = json::Str(v, "tag");
    if (!IsApp(b.app) || !Plain(b.version, "-.", 47) || !IsRepo(b.repo)) return std::nullopt;
    if (b.tag != b.version && b.tag != "v" + b.version) return std::nullopt;
    yyjson_val *files = json::Get(v, "files"), *file;
    if (!yyjson_is_arr(files)) return std::nullopt;
    size_t i, n;
    yyjson_arr_foreach(files, i, n, file) {
        ApprovedFile f{json::Str(file, "system"), json::Str(file, "name"), json::U64(file, "size"), json::Str(file, "sha256")};
        if (!Plain(f.system, "-", 24) || !Plain(f.name, "-._", 200) || f.name.front() == '.' || !f.size || f.size > kMaxFile || !IsHash(f.sha256)) return std::nullopt;
        b.files.push_back(std::move(f));
    }
    if (b.files.empty()) return std::nullopt;
    return b;
}

std::optional<TakenBack> ReadTakenBack(yyjson_val *v, bool paused) {
    TakenBack t;
    t.app = json::Str(v, "app"), t.paused = paused;
    t.reason = online::CleanText(json::Str(v, "reason"), 300);
    if (!IsApp(t.app)) return std::nullopt;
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
    for (const ApprovedFile &f : build.files) lines.push_back(f.sha256 + "  " + std::to_string(f.size) + "  " + f.system + "\n");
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
    // The public half of the key Infinity's owner approves with. Its other half is on no server. Another key goes beside
    // this one first, and this one leaves once everything is sealed with the new one.
    static const std::vector<std::string> keys = {"qPZF8q1NfBZGpqx4O4G2LgqG2gxF2IuK7NbbHZ9TlOM"};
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
        if (f.system != PlatformName(system) || !mods::HasFormat(f.name, system::ReadableArchiveFormats())) continue;
        if (list.About(build->app, f.sha256)) return std::nullopt; // the list says both: the safe one
        ReleaseAsset out;
        out.repo = build->repo, out.tag = build->tag, out.name = f.name, out.size = f.size, out.sha256 = f.sha256;
        return out;
    }
    return std::nullopt;
}

bool OlderThanTaken(const InstallFacts &facts, const ReleaseAsset &approved) {
    return !facts.mod_taken_version.empty() && update::CompareVersions(update::TagVersion(approved.tag), facts.mod_taken_version) < 0;
}

bool TakesApproved(const InstallFacts &facts, const ReleaseAsset &approved) {
    if (OlderThanTaken(facts, approved)) return false;
    if (!facts.mod_installed) return true;
    if (facts.mod_sha256.empty()) return false;
    // what the library remembers of this very folder, where it does: a mod can write anything into its own
    const std::string &has = facts.mod_taken_sha256.empty() ? facts.mod_version : facts.mod_taken_version;
    return update::CompareVersions(update::TagVersion(approved.tag), has) > 0;
}

std::optional<ApprovedRecord> ReadApprovedRecord(const fs::path &mod_dir) {
    std::ifstream in(mod_dir / kApprovedMarker, std::ios::binary);
    ApprovedRecord r;
    if (!std::getline(in, r.sha256) || !std::getline(in, r.version) || !IsHash(r.sha256) || !Plain(r.version, "-.", 47)) return std::nullopt;
    return r;
}

std::string ApprovedRecordText(const ApprovedRecord &record) { return record.sha256 + "\n" + record.version + "\n"; }

fs::path AwayFolder(const InstallFacts &facts) { return facts.install / ".infinity-away" / platform::FromUtf8(facts.game->infinity.mod->id); }

bool PutModAway(const InstallFacts &facts, std::string *error) {
    const fs::path place = ModFolder(facts), away = AwayFolder(facts);
    const fs::path leaving = place.parent_path() / platform::FromUtf8(".infinity-away-" + facts.game->infinity.mod->id);
    fs::path before = away; // one taken back earlier: gone once this one is in its place
    before += ".old";
    std::error_code ec, back;
    // out of its place at once, or not at all (a file of it in use): copied to another disk, half of it could stay behind
    fs::remove_all(leaving, ec);
    fs::rename(place, leaving, ec);
    if (ec) {
        if (error) *error = ec.message();
        return false;
    }
    fs::remove_all(before, ec);
    const bool had = fs::exists(away, ec);
    if (had) fs::rename(away, before, ec);
    else ec.clear();
    if (ec && error) *error = ec.message();
    if (ec || !config::MoveWhole(leaving, away, {}, error)) {
        if (had && !fs::exists(away, back)) fs::rename(before, away, back);
        fs::rename(leaving, place, back);
        return false;
    }
    fs::remove_all(before, ec);
    fs::remove_all(leaving, ec);
    return true;
}

ApprovedMods::ApprovedMods(Fetch fetch, fs::path kept, std::vector<std::string> keys)
    : fetch_(std::move(fetch)), kept_(std::move(kept)), keys_(std::move(keys)) {
    if (!kept_.empty()) {
        std::ifstream in(kept_, std::ios::binary);
        if (auto last = ParseApprovedList(std::string{std::istreambuf_iterator<char>(in), {}}, keys_)) {
            last->builds.clear(); // what may be installed is for today's list to say
            now_.list = std::make_shared<const ApprovedList>(std::move(*last));
        }
    }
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
        if (list && !kept_.empty()) {
            fs::path fresh = kept_;
            fresh += ".new";
            std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
            out << *text;
            out.close();
            std::error_code ec;
            if (!out.fail()) fs::rename(fresh, kept_, ec);
            if (out.fail() || ec) log::Warning("approved mods: the list could not be kept in {}", platform::ToUtf8(kept_));
        }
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
