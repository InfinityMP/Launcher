#include "core/settings/Settings.h"

#include <fstream>
#include <iterator>
#include <system_error>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::settings {

namespace fs = std::filesystem;
namespace json = core::games::json;

namespace {

std::string Quoted(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static const char *hex = "0123456789abcdef";
                out += "\\u00";
                out += hex[(c >> 4) & 15];
                out += hex[c & 15];
            } else {
                out += c;
            }
        }
    }
    return out + "\"";
}

} // namespace

JsonSettingsFile::JsonSettingsFile(fs::path file) : file_(std::move(file)) {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const json::Doc doc(text);
    for (auto &[key, value] : json::Map(doc.Root())) values_.emplace(key, value);
}

std::string JsonSettingsFile::Get(std::string_view key) const {
    std::lock_guard lock(mutex_);
    const auto it = values_.find(key);
    return it == values_.end() ? "" : it->second;
}

void JsonSettingsFile::Set(std::string_view key, const std::string &value) {
    std::lock_guard lock(mutex_);
    if (value.empty()) {
        if (const auto it = values_.find(key); it != values_.end()) values_.erase(it);
    } else {
        values_.insert_or_assign(std::string(key), value);
    }
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    std::ofstream out(file_, std::ios::binary | std::ios::trunc);
    out << Write(values_);
    if (!out) log::Warning("settings: {} could not be written", platform::ToUtf8(file_));
}

std::string JsonSettingsFile::Write(const std::map<std::string, std::string, std::less<>> &values) {
    std::string out = "{";
    bool first = true;
    for (const auto &[key, value] : values) {
        out += first ? "\n  " : ",\n  ";
        out += Quoted(key) + ": " + Quoted(value);
        first = false;
    }
    return out + (first ? "}\n" : "\n}\n");
}

} // namespace infinity::core::settings
