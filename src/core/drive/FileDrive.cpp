#include "core/drive/FileDrive.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <yyjson.h>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/system/HttpStream.h"

namespace infinity::core::drive {

namespace fs = std::filesystem;
namespace json = core::games::json;

namespace {

constexpr size_t kMaxJson = 4 * 1024 * 1024;
constexpr int kAttempts = 5;

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

// "http://host:port" of an absolute url; "" when it is not one.
std::string Origin(const std::string &url) {
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    const size_t end = url.find_first_of("/?#", scheme + 3);
    return url.substr(0, end);
}

// What a URL cannot carry as it is (a space, a non-ASCII byte), %-encoded; '%' already there is kept.
std::string Encoded(std::string_view s) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c <= 0x20 || c >= 0x7F || c == '"' || c == '<' || c == '>' || c == '\\' || c == '^' || c == '`' || c == '{' || c == '|' || c == '}') {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += ch;
        }
    }
    return out;
}

std::string Decoded(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// A name safe as one file in a folder: no separator, no "..", nothing Windows refuses.
bool SafeName(const std::string &name) {
    if (name.empty() || name == "." || name == ".." || name.size() > 200) return false;
    if (name.back() == '.' || name.back() == ' ') return false;
    return std::none_of(name.begin(), name.end(), [](char c) {
        return c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || static_cast<unsigned char>(c) < 0x20;
    });
}

std::optional<DriveFile> ReadFile(yyjson_val *v, const std::string &base) {
    DriveFile f;
    std::string url, kind;
    if (yyjson_is_str(v)) url = json::Str(v);
    else if (yyjson_is_obj(v)) {
        url = json::Str(v, "url");
        kind = Lower(json::Str(v, "kind"));
        if (kind.empty()) kind = Lower(json::Str(v, "type"));
        f.name = json::Str(v, "name");
        f.path = json::Str(v, "path");
        f.sha256 = Lower(json::Str(v, "sha256"));
        f.size = json::U64(v, "size");
    } else {
        return std::nullopt;
    }
    f.url = ResolveUrl(base, url);
    if (f.url.empty()) return std::nullopt;
    if (kind == "archive" || kind == "zip" || kind == "7z" || kind == "rar" || kind == "tar") f.kind = DriveKind::Archive;
    else if (kind == "nsp" || kind == "nsz") f.kind = DriveKind::Nsp;
    else if (kind.empty() || kind == "file") f.kind = DriveKind::File;
    else return std::nullopt;
    if (f.name.empty()) {
        std::string path = f.url.substr(Origin(f.url).size());
        path = path.substr(0, path.find_first_of("?#"));
        f.name = Decoded(path.substr(path.rfind('/') + 1));
    }
    if (!SafeName(f.name)) return std::nullopt;
    if (!f.sha256.empty() && (f.sha256.size() != 64 || !std::all_of(f.sha256.begin(), f.sha256.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; })))
        return std::nullopt;
    if (!f.path.empty() && system::SafeRelative(f.path, "").empty()) return std::nullopt;
    return f;
}

// What was downloaded from where, beside it: the same address and size again is not downloaded twice.
fs::path Marker(const fs::path &target) { return fs::path(target.native() + fs::path(".drive").native()); }

std::string MarkerText(const DriveFile &f) { return f.url + "\n" + std::to_string(f.size) + "\n" + f.sha256 + "\n"; }

bool Marked(const fs::path &target, const DriveFile &f) {
    std::error_code ec;
    if (!fs::exists(target, ec)) return false;
    std::ifstream in(Marker(target), std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str() == MarkerText(f);
}

void Mark(const fs::path &target, const DriveFile &f) { std::ofstream(Marker(target), std::ios::binary | std::ios::trunc) << MarkerText(f); }

// A file's name without its archive extensions: "Game.tar.gz" -> "Game".
std::string Stem(const std::string &name) {
    std::string s = name;
    for (const char *ext : {".gz", ".xz", ".bz2", ".zst", ".zip", ".7z", ".rar", ".tar", ".tgz"}) {
        const std::string e = ext;
        if (s.size() > e.size() && Lower(s.substr(s.size() - e.size())) == e) s.resize(s.size() - e.size());
    }
    return s.empty() ? name + ".d" : s;
}

bool Retryable(const system::DownloadResult &r) {
    using S = system::DownloadResult::Status;
    if (r.status == S::Network) return true;
    if (r.status == S::HttpError) return r.http_status == 0 || r.http_status == 408 || r.http_status == 429 || r.http_status >= 500;
    return r.status == S::SizeMismatch; // cut short
}

} // namespace

std::string DriveAddress(std::string_view typed) {
    std::string url = Trimmed(typed);
    if (url.empty() || std::any_of(url.begin(), url.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; })) return "";
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) url = "http://" + url;
    else if (const std::string s = Lower(url.substr(0, scheme)); s != "http" && s != "https") return "";
    else url = s + url.substr(scheme);
    const size_t host = url.find("://") + 3;
    const size_t end = url.find_first_of("/?#", host);
    const std::string authority = url.substr(host, end == std::string::npos ? std::string::npos : end - host);
    if (authority.empty() || authority.find('@') != std::string::npos) return "";
    url = url.substr(0, host) + Lower(authority) + (end == std::string::npos ? "" : url.substr(end));
    // a folder: its drive.json
    const std::string path = end == std::string::npos ? "" : url.substr(url.find_first_of("/?#", host));
    if (path.find_first_of("?#") == std::string::npos && Lower(path).find(".json") == std::string::npos) {
        while (!url.empty() && url.back() == '/') url.pop_back();
        url += "/drive.json";
    }
    return url;
}

std::string ResolveUrl(const std::string &base, std::string_view url_in) {
    const std::string url = Trimmed(url_in);
    if (url.empty()) return "";
    if (const size_t scheme = url.find("://"); scheme != std::string::npos) {
        const std::string s = Lower(url.substr(0, scheme));
        return s == "http" || s == "https" ? Encoded(s + url.substr(scheme)) : "";
    }
    if (url.find(':') != std::string::npos && url.find(':') < url.find('/')) return ""; // another scheme ("file:", "c:")
    const std::string origin = Origin(base);
    if (origin.empty()) return "";
    if (url.rfind("//", 0) == 0) return "";
    if (url[0] == '/') return Encoded(origin + url);
    std::string dir = base.substr(0, base.find_first_of("?#"));
    dir = dir.size() > origin.size() ? dir.substr(0, dir.rfind('/') + 1) : origin + "/";
    return Encoded(dir + url);
}

std::optional<FileDrive> ParseFileDrive(std::string_view text, const std::string &base, std::string *error) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root)) {
        if (error) *error = "not a drive.json (no JSON object)";
        return std::nullopt;
    }
    if (const double format = json::Num(root, "format", 1); format > 1) {
        if (error) *error = "drive.json format " + std::to_string(static_cast<int>(format)) + " is newer than this launcher reads";
        return std::nullopt;
    }
    FileDrive drive;
    size_t i, n;
    yyjson_val *key, *val;
    yyjson_obj_foreach(json::Get(root, "shared"), i, n, key, val) {
        if (auto f = ReadFile(val, base)) drive.shared[json::Str(key)] = std::move(*f);
        else log::Warning("file drive: shared {} left out (its address, name or kind is not one)", json::Str(key));
    }
    yyjson_obj_foreach(json::Get(root, "games"), i, n, key, val) {
        const std::string game = json::Str(key);
        size_t j, m;
        yyjson_val *input, *file;
        yyjson_obj_foreach(val, j, m, input, file) {
            if (auto f = ReadFile(file, base)) drive.games[game][json::Str(input)] = std::move(*f);
            else log::Warning("file drive: {} {} left out (its address, name or kind is not one)", game, json::Str(input));
        }
    }
    return drive;
}

DrivePlan PlanFromDrive(const FileDrive &drive, std::string_view game_id, const std::vector<games::ManifestInput> &wanted,
                        const std::vector<games::ManifestInput> &nsp_inputs) {
    DrivePlan plan;
    const auto game = drive.games.find(std::string(game_id));
    static const std::map<std::string, DriveFile> none;
    const auto &files = game == drive.games.end() ? none : game->second;
    auto find = [&](const games::ManifestInput &in) -> std::optional<DriveFile> {
        if (const auto it = files.find(in.id); it != files.end()) return it->second;
        if (!in.shared.empty())
            if (const auto it = drive.shared.find(in.shared); it != drive.shared.end()) return it->second;
        return std::nullopt;
    };
    const auto copy = files.find("game");
    const auto nsp_game = files.find("nsp.game");
    if (copy != files.end() && !(copy->second.kind == DriveKind::Nsp && !nsp_inputs.empty())) {
        plan.copy = copy->second;
    } else if (!nsp_inputs.empty() && (nsp_game != files.end() || copy != files.end())) {
        plan.nsp = true;
        plan.copy = nsp_game != files.end() ? nsp_game->second : copy->second;
        for (const games::ManifestInput &in : nsp_inputs)
            if (in.id != "nsp.game")
                if (auto f = find(in)) plan.inputs[in.id] = std::move(*f);
    } else {
        return plan;
    }
    for (const games::ManifestInput &in : wanted)
        if (in.id != "game")
            if (auto f = find(in)) plan.inputs[in.id] = std::move(*f);
    return plan;
}

std::optional<std::string> HttpDriveGet(const std::string &url, std::string *error) {
    std::string body;
    int status = 0;
    system::HttpStreamHandlers handlers;
    handlers.allow_http = true;
    handlers.headers = {"Accept: application/json", "Cache-Control: no-cache"};
    handlers.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= kMaxJson;
    };
    handlers.on_data = [&](const char *data, size_t size) {
        if (body.size() + size > kMaxJson) return false;
        body.append(data, size);
        return true;
    };
    const auto result = system::HttpGetStream(url, 0, handlers);
    if (status != 200 || result.aborted) {
        if (error) *error = status ? "it answered " + std::to_string(status) : result.error.empty() ? "no answer" : result.error;
        return std::nullopt;
    }
    return body;
}

FileDriveFetch::FileDriveFetch(system::IDownloader &downloader, Get get) : downloader_(downloader), get_(std::move(get)) {
    if (!get_) get_ = HttpDriveGet;
    worker_ = std::thread([this] { Work(); });
}

FileDriveFetch::~FileDriveFetch() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cancel_ = true;
    wake_.notify_all();
    worker_.join();
}

template <typename F> void FileDriveFetch::Set(F &&change) {
    std::lock_guard lock(mutex_);
    change(snapshot_);
    ++snapshot_.revision;
}

bool FileDriveFetch::Fetch(DriveRequest request) {
    {
        std::lock_guard lock(mutex_);
        if (busy_ || queued_) return false;
        cancel_ = false;
        const uint64_t revision = snapshot_.revision + 1;
        snapshot_ = DriveSnapshot{};
        snapshot_.phase = DriveSnapshot::Phase::Checking;
        snapshot_.game_id = request.game_id;
        snapshot_.revision = revision;
        queued_ = std::move(request);
    }
    wake_.notify_all();
    return true;
}

DriveSnapshot FileDriveFetch::Snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

void FileDriveFetch::Clear() {
    std::lock_guard lock(mutex_);
    if (busy_ || queued_) return;
    const uint64_t revision = snapshot_.revision + 1;
    snapshot_ = DriveSnapshot{};
    snapshot_.revision = revision;
}

void FileDriveFetch::Wait() const {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return !busy_ && !queued_; });
}

void FileDriveFetch::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || queued_.has_value(); });
        if (stop_) return;
        const DriveRequest request = std::move(*queued_);
        queued_.reset();
        busy_ = true;
        lock.unlock();
        Run(request);
        lock.lock();
        busy_ = false;
        idle_.notify_all();
    }
}

void FileDriveFetch::Run(const DriveRequest &request) {
    using Phase = DriveSnapshot::Phase;
    auto end = [&](Phase phase, std::string error) {
        if (cancel_) phase = Phase::Failed, error = "CANCELLED";
        log::Info("file drive: {}: {}", request.game_id, error.empty() ? "ready" : error);
        Set([&](DriveSnapshot &s) { s.phase = phase, s.error = std::move(error); });
    };
    std::string error;
    const auto text = get_(request.address, &error);
    if (!text) return end(Phase::NotFound, "the drive did not answer (" + error + ")");
    const auto drive = ParseFileDrive(*text, request.address, &error);
    if (!drive) return end(Phase::NotFound, error);
    const DrivePlan plan = PlanFromDrive(*drive, request.game_id, request.wanted, request.nsp_inputs);
    if (!plan.Covers()) return end(Phase::NotFound, "the drive has no copy of it");

    std::vector<std::pair<std::string, DriveFile>> files{{"", *plan.copy}};
    for (const auto &[id, f] : plan.inputs) files.emplace_back(id, f);
    uint64_t total = 0;
    for (const auto &[id, f] : files) total += f.size;
    log::Info("file drive: {} has {} file(s) on the drive", request.game_id, files.size());
    Set([&](DriveSnapshot &s) { s.phase = Phase::Downloading, s.files = static_cast<int>(files.size()), s.total = total, s.nsp = plan.nsp; });

    std::error_code ec;
    fs::create_directories(request.folder, ec);
    uint64_t done = 0;
    for (size_t k = 0; k < files.size(); ++k) {
        const auto &[id, f] = files[k];
        Set([&](DriveSnapshot &s) { s.file = static_cast<int>(k) + 1, s.name = f.name, s.retry = 0; });
        auto path = Take(f, request.folder, done, &error);
        if (!path) return end(Phase::Failed, f.name + ": " + error);
        done += f.size;
        Set([&](DriveSnapshot &s) {
            if (id.empty()) s.copy = *path;
            else s.inputs[id] = *path;
        });
    }
    end(Phase::Ready, "");
}

std::optional<fs::path> FileDriveFetch::Take(const DriveFile &f, const fs::path &folder, uint64_t before, std::string *error) {
    using Phase = DriveSnapshot::Phase;
    const fs::path file = folder / platform::FromUtf8(f.name);
    const fs::path unpacked = folder / platform::FromUtf8(Stem(f.name));
    const fs::path target = f.kind == DriveKind::Archive ? unpacked : file;
    auto input = [&]() -> fs::path { return f.kind == DriveKind::Archive && !f.path.empty() ? unpacked / system::SafeRelative(f.path, "") : target; };
    if (Marked(target, f)) {
        log::Info("file drive: {} is here already", f.name);
        return input();
    }
    system::DownloadRequest get;
    get.url = f.url;
    get.destination = file;
    get.expected_size = f.size;
    get.expected_sha256 = f.sha256;
    get.allow_http = true;
    system::DownloadResult got;
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        if (attempt) {
            Set([&](DriveSnapshot &s) { s.retry = attempt; });
            // 2, 4, 8, 16 s; the .part is kept and resumed
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1 << attempt);
            while (!cancel_ && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (cancel_) break;
        got = downloader_.Download(
            get,
            [&](const system::DownloadProgress &p) {
                Set([&](DriveSnapshot &s) {
                    s.received = before + p.received;
                    if (!f.size && p.total) s.total = std::max<uint64_t>(s.total, before + p.total);
                    s.bytes_per_second = p.bytes_per_second;
                });
            },
            cancel_);
        if (got.Ok() || !Retryable(got)) break;
        log::Info("file drive: {} stopped ({}); tried again", f.name, got.error);
    }
    if (!got.Ok()) {
        *error = cancel_ ? "CANCELLED" : got.error.empty() ? "the download failed" : got.error;
        return std::nullopt;
    }
    if (f.kind != DriveKind::Archive) {
        Mark(file, f);
        return input();
    }
    Set([&](DriveSnapshot &s) { s.phase = Phase::Unpacking; });
    std::error_code ec;
    fs::remove_all(unpacked, ec);
    const auto result = system::ExtractArchive(file, unpacked, "", [](uint64_t) {}, cancel_);
    if (!result.ok) {
        *error = cancel_ ? "CANCELLED" : "it could not be unpacked: " + result.error;
        return std::nullopt;
    }
    Mark(unpacked, f);
    fs::remove(file, ec); // unpacked: the archive is not kept twice
    Set([&](DriveSnapshot &s) { s.phase = Phase::Downloading; });
    const fs::path in = input();
    if (!fs::exists(in, ec)) {
        *error = "it has no " + f.path;
        return std::nullopt;
    }
    return in;
}

std::string DriveTemplate(const std::vector<DriveTemplateGame> &games) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    yyjson_mut_val *shared = yyjson_mut_obj(doc);
    yyjson_mut_val *list = yyjson_mut_obj(doc);
    for (const DriveTemplateGame &g : games) {
        yyjson_mut_val *files = yyjson_mut_obj(doc);
        for (const games::ManifestInput &in : g.inputs) {
            if (!in.shared.empty()) {
                if (!yyjson_mut_obj_get(shared, in.shared.c_str())) yyjson_mut_obj_add_strcpy(doc, shared, in.shared.c_str(), "");
                continue;
            }
            const char *hint = in.id == "game" ? (in.folder ? "archive of the folder, or the file" : "the file") : in.optional ? "optional" : "";
            yyjson_mut_val *file = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, file, "url", "");
            if (in.id == "game" && in.folder && !in.file) yyjson_mut_obj_add_str(doc, file, "kind", "archive");
            if (*hint) yyjson_mut_obj_add_str(doc, file, "note", hint);
            yyjson_mut_obj_add_val(doc, files, in.id.c_str(), file);
        }
        if (g.nsp) {
            yyjson_mut_val *file = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, file, "url", "");
            yyjson_mut_obj_add_str(doc, file, "kind", "nsp");
            yyjson_mut_obj_add_str(doc, file, "note", "instead of game: the game's NSP (nsp.update for its update)");
            yyjson_mut_obj_add_val(doc, files, "nsp.game", file);
            if (!yyjson_mut_obj_get(shared, "switch.prod-keys")) yyjson_mut_obj_add_str(doc, shared, "switch.prod-keys", "");
        }
        yyjson_mut_obj_add_val(doc, list, g.id.c_str(), files);
    }
    yyjson_mut_obj_add_val(doc, root, "shared", shared);
    yyjson_mut_obj_add_val(doc, root, "games", list);
    size_t length = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, &length);
    std::string out = text ? std::string(text, length) : std::string();
    std::free(text);
    yyjson_mut_doc_free(doc);
    return out + "\n";
}

} // namespace infinity::core::drive
