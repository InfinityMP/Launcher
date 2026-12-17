#include "core/games/RecompLauncherLibrary.h"

#include <fstream>
#include <sstream>

#include "core/games/JsonRead.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

using namespace json;
namespace fs = std::filesystem;

fs::path RecompLauncherDataDir() {
#if defined(_WIN32)
    const fs::path appdata = platform::EnvPath("APPDATA");
    return appdata.empty() ? fs::path() : appdata / "com.recomplauncher.app";
#elif defined(__APPLE__)
    const fs::path home = platform::EnvPath("HOME");
    return home.empty() ? fs::path() : home / "Library/Application Support/com.recomplauncher.app";
#else
    fs::path data = platform::EnvPath("XDG_DATA_HOME");
    if (data.empty()) {
        const fs::path home = platform::EnvPath("HOME");
        if (home.empty()) return {};
        data = home / ".local/share";
    }
    return data / "com.recomplauncher.app";
#endif
}

std::vector<RecompLauncherEntry> ParseRecompLauncherLibrary(std::string_view text) {
    std::vector<RecompLauncherEntry> out;
    const Doc doc(text);
    yyjson_val *installed = Get(doc.Root(), "installed");
    if (!yyjson_is_obj(installed)) return out;
    size_t i, n;
    yyjson_val *key, *val;
    yyjson_obj_foreach(installed, i, n, key, val) {
        if (!yyjson_is_obj(val)) continue;
        RecompLauncherEntry e;
        e.id = Str(key);
        e.name = Str(val, "name");
        e.repo = Str(val, "repo");
        e.tag = Str(val, "tag");
        e.version = Str(val, "version");
        e.path = platform::FromUtf8(Str(val, "path"));
        e.exe = Str(val, "exe");
        e.set_up = Bool(val, "set_up");
        e.auto_update = Bool(val, "auto_update");
        e.pinned = Bool(val, "pinned");
        if (!e.path.empty()) out.push_back(std::move(e));
    }
    return out;
}

std::vector<RecompLauncherEntry> ReadRecompLauncherLibrary(const fs::path &data_dir) {
    if (data_dir.empty()) return {};
    std::ifstream in(data_dir / "library.json", std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    return ParseRecompLauncherLibrary(text.str());
}

} // namespace infinity::core::games
