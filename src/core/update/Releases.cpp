#include "core/update/Releases.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include <yyjson.h>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/HttpStream.h"

namespace infinity::core::update {

namespace json = core::games::json;

namespace {

constexpr size_t kMaxBytes = 2 * 1024 * 1024;

bool IsDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
bool IsLetter(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

// The letters text starts with, in lower case.
std::string Word(std::string_view text) {
    std::string word;
    for (size_t i = 0; i < text.size() && IsLetter(text[i]); ++i) word += Lower(text[i]);
    return word;
}

Stage StageOfWord(std::string_view word) {
    if (word == "alpha") return Stage::Alpha;
    if (word == "beta") return Stage::Beta;
    if (word == "rc" || word == "pre" || word == "prerelease" || word == "preview") return Stage::Candidate;
    return Stage::Final;
}

// A version without what is before its numbers: a "v", and a stage said first ("alpha-v").
std::string_view Bare(std::string_view v) {
    if (const std::string word = Word(v); StageOfWord(word) != Stage::Final && word.size() < v.size() && !IsDigit(v[word.size()]))
        v.remove_prefix(word.size() + 1);
    if (!v.empty() && Lower(v.front()) == 'v') v.remove_prefix(1);
    return v;
}

// What is after a version's "-", its numbers compared as numbers: "rc.2" before "rc.10", "rc1" the same as "rc.1".
int CompareSuffixes(std::string_view a, std::string_view b) {
    auto separators = [](std::string_view &s) {
        while (!s.empty() && !IsDigit(s.front()) && !IsLetter(s.front())) s.remove_prefix(1);
    };
    auto number = [](std::string_view &s) {
        unsigned long long n = 0;
        for (; !s.empty() && IsDigit(s.front()); s.remove_prefix(1)) n = n * 10 + static_cast<unsigned>(s.front() - '0');
        return n;
    };
    for (;;) {
        separators(a), separators(b);
        if (a.empty() || b.empty()) return a.empty() == b.empty() ? 0 : a.empty() ? -1 : 1;
        if (IsDigit(a.front()) && IsDigit(b.front())) {
            if (const auto x = number(a), y = number(b); x != y) return x < y ? -1 : 1;
            continue;
        }
        if (const char x = Lower(a.front()), y = Lower(b.front()); x != y) return x < y ? -1 : 1;
        a.remove_prefix(1), b.remove_prefix(1);
    }
}

// A release of GitHub's JSON; nothing for a draft (or one that is not a release).
std::optional<Release> ReleaseFrom(yyjson_val *root) {
    Release r;
    r.tag = json::Str(root, "tag_name");
    if (r.tag.empty() || json::Bool(root, "draft")) return std::nullopt;
    r.version = TagVersion(r.tag);
    r.notes = json::Str(root, "body");
    r.prerelease = json::Bool(root, "prerelease") || StageOf(r.tag) != Stage::Final;
    yyjson_val *assets = json::Get(root, "assets");
    size_t i, n;
    yyjson_val *a;
    if (yyjson_is_arr(assets)) {
        yyjson_arr_foreach(assets, i, n, a) {
            ReleaseAsset asset;
            asset.name = json::Str(a, "name");
            asset.url = json::Str(a, "browser_download_url");
            asset.size = json::U64(a, "size");
            const std::string digest = json::Str(a, "digest");
            if (digest.rfind("sha256:", 0) == 0 && digest.size() == 7 + 64) {
                asset.sha256 = digest.substr(7);
                for (char &c : asset.sha256) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            if (!asset.name.empty() && asset.url.rfind("https://", 0) == 0) r.assets.push_back(std::move(asset));
        }
    }
    return r;
}

yyjson_mut_val *ReleaseJson(yyjson_mut_doc *doc, const Release &release) {
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_obj_add_strcpy(doc, root, "tag_name", release.tag.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "body", release.notes.c_str());
    yyjson_mut_obj_add_bool(doc, root, "prerelease", release.prerelease);
    yyjson_mut_val *assets = yyjson_mut_arr(doc);
    for (const ReleaseAsset &a : release.assets) {
        yyjson_mut_val *o = yyjson_mut_arr_add_obj(doc, assets);
        yyjson_mut_obj_add_strcpy(doc, o, "name", a.name.c_str());
        yyjson_mut_obj_add_strcpy(doc, o, "browser_download_url", a.url.c_str());
        yyjson_mut_obj_add_uint(doc, o, "size", a.size);
        if (!a.sha256.empty()) yyjson_mut_obj_add_strcpy(doc, o, "digest", ("sha256:" + a.sha256).c_str());
    }
    yyjson_mut_obj_add_val(doc, root, "assets", assets);
    return root;
}

std::string Written(yyjson_mut_doc *doc) {
    size_t length = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &length);
    std::string out = text ? std::string(text, length) : std::string();
    free(text);
    yyjson_mut_doc_free(doc);
    return out;
}

} // namespace

// A stage is a word of its own in the tag ("alpha-v2.0.19-rc.1", "v1.0.0-beta2"); the first one said.
Stage StageOf(std::string_view tag) {
    for (size_t i = 0; i < tag.size();) {
        const std::string word = Word(tag.substr(i));
        if (const Stage stage = StageOfWord(word); stage != Stage::Final) return stage;
        i += std::max<size_t>(word.size(), 1);
    }
    return Stage::Final;
}

std::string TagVersion(std::string_view tag) { return std::string(Bare(tag)); }

const Release *NewestRelease(const std::vector<Release> &releases) {
    const Release *newest = nullptr;
    for (const Release &r : releases) {
        if (newest && r.prerelease != newest->prerelease ? r.prerelease : newest && CompareVersions(r.version, newest->version) <= 0) continue;
        newest = &r;
    }
    return newest;
}

std::optional<Release> ParseGitHubRelease(std::string_view text) {
    const json::Doc doc(text);
    return ReleaseFrom(doc.Root());
}

std::optional<std::vector<Release>> ParseGitHubReleases(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_arr(root)) return std::nullopt;
    std::vector<Release> out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(root, i, n, v) {
        if (auto r = ReleaseFrom(v)) out.push_back(std::move(*r));
    }
    return out;
}

int CompareVersions(std::string_view a, std::string_view b) {
    a = Bare(a), b = Bare(b);
    const size_t da = a.find('-'), db = b.find('-');
    std::string_view ca = a.substr(0, da), cb = b.substr(0, db);
    while (!ca.empty() || !cb.empty()) {
        auto take = [](std::string_view &s) {
            unsigned long long v = 0;
            size_t i = 0;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) v = v * 10 + static_cast<unsigned>(s[i++] - '0');
            while (i < s.size() && s[i] != '.') ++i;
            s.remove_prefix(std::min(s.size(), i + 1));
            return v;
        };
        const auto x = take(ca), y = take(cb);
        if (x != y) return x < y ? -1 : 1;
    }
    const bool sa = da != std::string_view::npos, sb = db != std::string_view::npos;
    if (sa != sb) return sa ? -1 : 1; // 1.0.0-rc1 before 1.0.0
    return sa ? CompareSuffixes(a.substr(da), b.substr(db)) : 0;
}

const ReleaseAsset *LauncherAsset(const Release &release, bool windows, bool appimage, bool package) {
    if (package) {
        const std::string_view zip = windows    ? "infinity-launcher-windows-x64.zip"
                                     : appimage ? "infinity-launcher-x86_64.AppImage.zip"
                                                : "infinity-launcher-linux-x86_64.zip";
        for (const ReleaseAsset &a : release.assets)
            if (a.name == zip) return &a;
    }
    const std::string_view want = windows ? "infinity-launcher-windows-x64.exe" : appimage ? "infinity-launcher-x86_64.AppImage" : "infinity-launcher-linux-x86_64";
    for (const ReleaseAsset &a : release.assets)
        if (a.name == want) return &a;
    return nullptr;
}

const ReleaseAsset *UpdaterAsset(const Release &release, bool windows) {
    const std::string_view want = windows ? "infinity-updater-windows-x64.exe" : "infinity-updater-linux-x86_64";
    for (const ReleaseAsset &a : release.assets)
        if (a.name == want) return &a;
    return nullptr;
}

std::optional<std::string> GitHubReleases::Get(const std::string &url, int *answered) const {
    std::string body;
    int status = 0;
    system::HttpStreamHandlers handlers;
    handlers.on_response = [&](int s, uint64_t length) {
        status = s;
        return s == 200 && length <= kMaxBytes;
    };
    handlers.on_data = [&](const char *data, size_t size) {
        if (body.size() + size > kMaxBytes) return false;
        body.append(data, size);
        return true;
    };
    const auto result = system::HttpGetStream(url, 0, handlers);
    if (answered) *answered = status;
    if (status != 200 || result.aborted) {
        if (status != 404) log::Info("update: {} answered {} {}", url, status, result.error); // 404: no release yet
        return std::nullopt;
    }
    return body;
}

std::optional<Release> GitHubReleases::Latest() {
    int status = 0;
    if (const auto body = Get("https://api.github.com/repos/" + repo_ + "/releases/latest", &status)) {
        if (auto latest = ParseGitHubRelease(*body); latest && !latest->prerelease) return latest;
    } else if (status != 404) { // refused or offline: the list would be too
        return std::nullopt;
    }
    const auto all = All();
    const Release *newest = all ? NewestRelease(*all) : nullptr;
    return newest ? std::optional(*newest) : std::nullopt;
}

std::optional<std::vector<Release>> GitHubReleases::All() {
    const auto body = Get("https://api.github.com/repos/" + repo_ + "/releases?per_page=30");
    return body ? ParseGitHubReleases(*body) : std::nullopt;
}

std::string GitHubReleaseJson(const Release &release) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_doc_set_root(doc, ReleaseJson(doc, release));
    return Written(doc);
}

std::string GitHubReleasesJson(const std::vector<Release> &releases) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_arr(doc);
    for (const Release &r : releases) yyjson_mut_arr_append(root, ReleaseJson(doc, r));
    yyjson_mut_doc_set_root(doc, root);
    return Written(doc);
}
} // namespace infinity::core::update
