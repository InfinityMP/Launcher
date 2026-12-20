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

namespace {

// GitHub's API said no to an anonymous client: its rate limit is spent (403 or 429)
bool Refused(int status) { return status == 403 || status == 429; }

} // namespace

std::optional<Release> GitHubReleases::Latest() {
    int status = 0;
    if (const auto body = Get("https://api.github.com/repos/" + repo_ + "/releases/latest", &status)) {
        if (auto latest = ParseGitHubRelease(*body); latest && !latest->prerelease) return latest;
    } else if (Refused(status)) {
        log::Info("update: GitHub's API refused ({}); {} asked on its pages", status, repo_);
        return GitHubPages(repo_).Latest();
    } else if (status != 404) { // offline: the list would be too
        return std::nullopt;
    }
    const auto all = All();
    const Release *newest = all ? NewestRelease(*all) : nullptr;
    return newest ? std::optional(*newest) : std::nullopt;
}

std::optional<std::vector<Release>> GitHubReleases::All() {
    int status = 0;
    const auto body = Get("https://api.github.com/repos/" + repo_ + "/releases?per_page=30", &status);
    if (!body && Refused(status)) return GitHubPages(repo_).All();
    return body ? ParseGitHubReleases(*body) : std::nullopt;
}

std::vector<std::string> TagsFor(std::string_view typed) {
    while (!typed.empty() && std::isspace(static_cast<unsigned char>(typed.front()))) typed.remove_prefix(1);
    while (!typed.empty() && std::isspace(static_cast<unsigned char>(typed.back()))) typed.remove_suffix(1);
    if (typed.empty() || typed.size() > 64) return {};
    for (const char c : typed)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '_' && c != '+') return {};
    const std::string text(typed);
    if (text[0] == 'v' || text[0] == 'V') return {text, text.substr(1)};
    return {"v" + text, text};
}

namespace {

// A tag or file name as a URL carries it: %XX decoded.
std::string UrlDecoded(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::strtol(std::string(s.substr(i + 1, 2)).c_str(), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// The character entities a feed escapes, as text (&lt; &gt; &amp; &quot; &#39; &#NN;).
std::string Unescaped(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        const size_t end = s.find(';', i);
        if (end == std::string_view::npos || end - i > 8) {
            out += s[i];
            continue;
        }
        const std::string_view name = s.substr(i + 1, end - i - 1);
        if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "amp") out += '&';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        else if (name.size() > 1 && name[0] == '#') {
            const long code = name[1] == 'x' ? std::strtol(std::string(name.substr(2)).c_str(), nullptr, 16) : std::strtol(std::string(name.substr(1)).c_str(), nullptr, 10);
            if (code > 0 && code < 0x80) out += static_cast<char>(code);
            else if (code >= 0x80 && code < 0x800) out += static_cast<char>(0xC0 | (code >> 6)), out += static_cast<char>(0x80 | (code & 0x3F));
            else if (code >= 0x800 && code < 0x10000)
                out += static_cast<char>(0xE0 | (code >> 12)), out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += std::string(s.substr(i, end - i + 1));
        }
        i = end;
    }
    return out;
}

// A release's notes as GitHub renders them (HTML) put back to plain lines: a list item "- ", the tags gone.
std::string HtmlText(std::string_view html) {
    std::string out;
    for (size_t i = 0; i < html.size(); ++i) {
        if (html[i] != '<') {
            out += html[i];
            continue;
        }
        const size_t end = html.find('>', i);
        if (end == std::string_view::npos) break;
        std::string tag;
        for (size_t k = i + 1; k < end && (IsLetter(html[k]) || IsDigit(html[k]) || html[k] == '/'); ++k) tag += Lower(html[k]);
        if (tag == "li") out += "- ";
        else if (tag == "br" || tag == "/p" || tag == "/li" || tag == "/h1" || tag == "/h2" || tag == "/h3" || tag == "/h4" || tag == "/ul" || tag == "/ol") out += '\n';
        i = end;
    }
    std::string text = Unescaped(out);
    // no more than one empty line in a row, none at the ends
    std::string tidy;
    int newlines = 0;
    for (const char c : text) {
        if (c == '\n') {
            if (++newlines <= 2 && !tidy.empty()) tidy += c;
        } else {
            newlines = 0;
            tidy += c;
        }
    }
    while (!tidy.empty() && (tidy.back() == '\n' || tidy.back() == ' ')) tidy.pop_back();
    return tidy;
}

// The text between <name ...> and </name> from `from` on; `at` set past it.
std::optional<std::string_view> Element(std::string_view xml, std::string_view name, size_t from, size_t *at) {
    const std::string open = "<" + std::string(name);
    size_t start = xml.find(open, from);
    while (start != std::string_view::npos && start + open.size() < xml.size() && xml[start + open.size()] != '>' && xml[start + open.size()] != ' ')
        start = xml.find(open, start + 1);
    if (start == std::string_view::npos) return std::nullopt;
    const size_t body = xml.find('>', start);
    if (body == std::string_view::npos) return std::nullopt;
    if (xml[body - 1] == '/') { // <link ... />: its attributes are what it says
        if (at) *at = body + 1;
        return xml.substr(start, body + 1 - start);
    }
    const std::string close = "</" + std::string(name) + ">";
    const size_t end = xml.find(close, body);
    if (end == std::string_view::npos) return std::nullopt;
    if (at) *at = end + close.size();
    return xml.substr(body + 1, end - body - 1);
}

} // namespace

std::optional<std::vector<Release>> ParseReleasesAtom(std::string_view xml) {
    if (xml.find("<feed") == std::string_view::npos) return std::nullopt;
    std::vector<Release> out;
    size_t at = 0;
    while (const auto entry = Element(xml, "entry", at, &at)) {
        Release r;
        size_t inner = 0;
        while (const auto link = Element(*entry, "link", inner, &inner)) {
            const size_t tag_at = link->find("/releases/tag/");
            if (tag_at == std::string_view::npos) continue;
            const size_t start = tag_at + 14, end = link->find('"', start);
            if (end == std::string_view::npos) continue;
            r.tag = UrlDecoded(link->substr(start, end - start));
            break;
        }
        if (r.tag.empty()) continue;
        r.version = TagVersion(r.tag);
        r.prerelease = StageOf(r.tag) != Stage::Final;
        if (const auto content = Element(*entry, "content", 0, nullptr)) r.notes = HtmlText(Unescaped(*content));
        out.push_back(std::move(r));
    }
    return out;
}

std::vector<ReleaseAsset> ParseExpandedAssets(std::string_view html, std::string_view tag) {
    std::vector<ReleaseAsset> out;
    const std::string marker = "/releases/download/";
    size_t at = 0;
    while ((at = html.find(marker, at)) != std::string_view::npos) {
        // the link's path: from its opening quote to its closing one
        const size_t open = html.rfind('"', at), close = html.find('"', at);
        if (open == std::string_view::npos || close == std::string_view::npos) break;
        const std::string_view path = html.substr(open + 1, close - open - 1);
        at = close;
        const size_t rest = path.find(marker) + marker.size();
        const size_t slash = path.find('/', rest);
        if (slash == std::string_view::npos || UrlDecoded(path.substr(rest, slash - rest)) != tag) continue;
        ReleaseAsset a;
        a.name = UrlDecoded(path.substr(slash + 1));
        if (a.name.empty() || a.name.find('/') != std::string::npos) continue;
        if (std::any_of(out.begin(), out.end(), [&](const ReleaseAsset &o) { return o.name == a.name; })) continue;
        a.url = path.rfind("https://", 0) == 0 ? std::string(path) : "https://github.com" + std::string(path);
        // its digest: the first "sha256:" before the next file's link
        const size_t next = html.find(marker, close);
        const std::string_view block = html.substr(close, next == std::string_view::npos ? std::string_view::npos : next - close);
        if (const size_t d = block.find("sha256:"); d != std::string_view::npos && d + 7 + 64 <= block.size()) {
            const std::string_view hex = block.substr(d + 7, 64);
            if (std::all_of(hex.begin(), hex.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }))
                for (const char c : hex) a.sha256 += Lower(c);
        }
        out.push_back(std::move(a));
    }
    return out;
}

namespace {

std::optional<std::string> PageGet(const std::string &url, int *answered) {
    std::string body;
    int status = 0;
    system::HttpStreamHandlers handlers;
    handlers.headers = {"Accept: text/html, application/atom+xml"};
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
        if (status != 404) log::Info("update: {} answered {} {}", url, status, result.error);
        return std::nullopt;
    }
    return body;
}

} // namespace

std::optional<std::vector<Release>> GitHubPages::Feed() const {
    const auto body = PageGet("https://github.com/" + repo_ + "/releases.atom", nullptr);
    return body ? ParseReleasesAtom(*body) : std::nullopt;
}

std::optional<std::vector<ReleaseAsset>> GitHubPages::Assets(const std::string &tag) const {
    const auto body = PageGet("https://github.com/" + repo_ + "/releases/expanded_assets/" + tag, nullptr);
    if (!body) return std::nullopt;
    return ParseExpandedAssets(*body, tag);
}

std::optional<Release> GitHubPages::Latest() {
    const auto feed = Feed();
    const Release *newest = feed ? NewestRelease(*feed) : nullptr;
    if (!newest) return std::nullopt;
    Release latest = *newest;
    const auto assets = Assets(latest.tag);
    if (!assets) return std::nullopt;
    latest.assets = *assets;
    return latest;
}

std::optional<std::vector<Release>> GitHubPages::All() {
    auto feed = Feed();
    if (!feed) return std::nullopt;
    for (Release &r : *feed)
        if (const auto assets = Assets(r.tag)) r.assets = *assets;
    return feed;
}

std::optional<Release> GitHubPages::Tagged(const std::string &version) {
    for (const std::string &tag : TagsFor(version)) {
        const auto assets = Assets(tag);
        if (!assets) continue;
        Release r;
        r.tag = tag;
        r.version = TagVersion(tag);
        r.prerelease = StageOf(tag) != Stage::Final;
        r.assets = *assets;
        // its notes, when the feed still lists it
        if (const auto feed = Feed())
            for (const Release &f : *feed)
                if (f.tag == tag) r.notes = f.notes;
        log::Info("update: {} {} found on GitHub's pages ({} files)", repo_, tag, r.assets.size());
        return r;
    }
    return std::nullopt;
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
