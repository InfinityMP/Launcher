#include "core/games/Placeholders.h"

#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

Placeholders::Placeholders(const fs::path &install) : install_(fs::absolute(install).lexically_normal()) {
    values_["install"] = platform::ToUtf8(install_);
    values_["data"] = platform::ToUtf8(Data());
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
}

Placeholders &Placeholders::Input(const std::string &id, const fs::path &path) {
    values_["input:" + id] = platform::ToUtf8(path);
    return *this;
}

Placeholders &Placeholders::Set(const std::string &name, const std::string &value) {
    values_[name] = value;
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
        const auto it = values_.find(text.substr(open + 1, close - open - 1));
        if (it != values_.end()) out += it->second;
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

} // namespace infinity::core::games
