#include "core/games/Placeholders.h"

#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "core/games/JsonRead.h"

#include "core/platform/Paths.h"
#include "core/settings/Ini.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

fs::path Normal(const fs::path &p) { return p.empty() ? p : fs::absolute(p).lexically_normal(); }

// {json:<file>:<key>} and {ini:<file>:<key>}: the text <key> holds in <install>/<file>; nothing when it is not there.
std::optional<std::string> FileValue(const fs::path &install, const std::string &name) {
    const size_t start = name.starts_with("json:") ? 5 : name.starts_with("ini:") ? 4 : 0;
    const size_t colon = name.rfind(':');
    if (!start || colon <= start) return std::nullopt;
    std::ifstream in(install / platform::FromUtf8(name.substr(start, colon - start)), std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    const std::string key = name.substr(colon + 1);
    const std::string value = start == 5 ? json::Str(json::Doc(text.str()).Root(), key.c_str()) : settings::IniValue(text.str(), key).value_or("");
    if (value.empty()) return std::nullopt;
    return value;
}
} // namespace

Placeholders::Placeholders(const fs::path &install, const RecompPaths &own)
    : install_(fs::absolute(install).lexically_normal()), own_{.program = Normal(own.program), .mods = Normal(own.mods), .data = Normal(own.data)} {
    data_ = own_.data.empty() ? install_ / "recompdata" : own_.data;
    values_["install"] = platform::ToUtf8(install_);
    values_["data"] = platform::ToUtf8(data_);
    const fs::path home = platform::EnvPath(
#if defined(_WIN32)
        "USERPROFILE"
#else
        "HOME"
#endif
    );
    values_["home"] = platform::ToUtf8(home);
#if defined(_WIN32)
    values_["appdata"] = platform::ToUtf8(platform::EnvPath("APPDATA"));
    values_["local"] = platform::ToUtf8(platform::EnvPath("LOCALAPPDATA"));
    values_["config"] = values_["appdata"];
    values_["documents"] = platform::ToUtf8(home / "Documents");
#else
    const fs::path data = platform::EnvPath("XDG_DATA_HOME").empty() ? home / ".local/share" : platform::EnvPath("XDG_DATA_HOME");
    const fs::path config = platform::EnvPath("XDG_CONFIG_HOME").empty() ? home / ".config" : platform::EnvPath("XDG_CONFIG_HOME");
    values_["appdata"] = platform::ToUtf8(data);
    values_["local"] = platform::ToUtf8(data);
    values_["config"] = platform::ToUtf8(config);
    values_["documents"] = platform::ToUtf8(home / "Documents");
#endif
#if defined(_WIN32)
    BuildFor(true);
#else
    BuildFor(false);
#endif
}

Placeholders &Placeholders::BuildFor(bool windows) {
    values_["exe"] = windows ? ".exe" : "";
    values_["lib"] = windows ? ".dll" : ".so";
    return *this;
}

Placeholders &Placeholders::Input(const std::string &id, const fs::path &path) {
    values_["input:" + id] = platform::ToUtf8(path);
    return *this;
}

Placeholders &Placeholders::Set(const std::string &name, const std::string &value) {
    values_[name] = value;
    return *this;
}

Placeholders &Placeholders::SetLazy(const std::string &name, std::function<std::string(const Placeholders &)> value) {
    lazy_[name] = std::move(value);
    return *this;
}

Placeholders &Placeholders::WindowsUser(const fs::path &appdata) {
    const fs::path user = appdata.parent_path().parent_path(); // <user>/AppData/Roaming
    values_["appdata"] = values_["config"] = platform::ToUtf8(appdata);
    values_["local"] = platform::ToUtf8(appdata.parent_path() / "Local");
    values_["documents"] = platform::ToUtf8(user / "Documents");
    values_["home"] = platform::ToUtf8(user);
    return *this;
}

std::string Placeholders::Expand(const std::string &text) const {
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        const size_t open = text.find('{', i);
        if (open == std::string::npos) break;
        const size_t close = text.find('}', open);
        if (close == std::string::npos) break;
        out.append(text, i, open - i);
        const std::string name = text.substr(open + 1, close - open - 1);
        const auto it = values_.find(name);
        if (it != values_.end()) out += it->second;
        else if (const auto lazy = lazy_.find(name); lazy != lazy_.end()) out += lazy->second(*this);
        else if (const auto value = FileValue(install_, name)) out += *value;
        else out.append(text, open, close - open + 1);
        i = close + 1;
    }
    out.append(text, i);
    return out;
}

std::vector<std::string> Placeholders::Expand(const std::vector<std::string> &texts) const {
    std::vector<std::string> out;
    out.reserve(texts.size());
    for (const std::string &t : texts) out.push_back(Expand(t));
    return out;
}

fs::path Placeholders::Path(const std::string &text) const {
    fs::path p = platform::FromUtf8(Expand(text));
    return p.is_absolute() ? p.lexically_normal() : (install_ / p).lexically_normal();
}

fs::path Placeholders::Mods(const std::string &mods_dir) const { return own_.mods.empty() ? Path(mods_dir) : own_.mods; }

fs::path Placeholders::Program(const std::vector<std::string> &candidates) const {
    if (!own_.program.empty()) return own_.program;
    std::error_code ec;
    for (const std::string &c : candidates)
        if (const fs::path p = Path(c); fs::is_regular_file(p, ec)) return p;
    return candidates.empty() ? fs::path() : Path(candidates.front());
}

} // namespace infinity::core::games
