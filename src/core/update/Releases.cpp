#include "core/update/Releases.h"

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

std::string_view Bare(std::string_view v) {
    if (!v.empty() && (v.front() == 'v' || v.front() == 'V')) v.remove_prefix(1);
    return v;
}

// A release of GitHub's JSON; nothing for a draft (or one that is not a release).
std::optional<Release> ReleaseFrom(yyjson_val *root) {
    Release r;
    r.tag = json::Str(root, "tag_name");
    if (r.tag.empty() || json::Bool(root, "draft")) return std::nullopt;
    r.version = std::string(Bare(r.tag));
    r.notes = json::Str(root, "body");
    r.prerelease = json::Bool(root, "prerelease");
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

std::optional<Release> ParseGitHubRelease(std::string_view text) {
    const json::Doc doc(text);
    std::optional<Release> r = ReleaseFrom(doc.Root());
    if (r && r->prerelease) return std::nullopt; // the latest: never a pre-release
    return r;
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
    return sa ? a.substr(da).compare(b.substr(db)) : 0;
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

std::optional<std::string> GitHubReleases::Get(const std::string &url) const {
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
    if (status != 200 || result.aborted) {
        if (status != 404) log::Info("update: {} answered {} {}", url, status, result.error); // 404: no release yet
        return std::nullopt;
    }
    return body;
}

std::optional<Release> GitHubReleases::Latest() {
    const auto body = Get("https://api.github.com/repos/" + repo_ + "/releases/latest");
    return body ? ParseGitHubRelease(*body) : std::nullopt;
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
