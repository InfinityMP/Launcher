#include "core/shares/ShareWords.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <initializer_list>
#include <sstream>

namespace infinity::core::shares {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool Has(const std::string &words, std::initializer_list<const char *> any) {
    for (const char *w : any)
        if (words.find(w) != std::string::npos) return true;
    return false;
}

std::string Unspace(std::string s) {
    for (size_t at; (at = s.find("\\040")) != std::string::npos;) s.replace(at, 4, " ");
    return s;
}

} // namespace

std::vector<std::pair<ShareAddress, std::string>> ParseMounts(std::string_view proc_mounts) {
    std::vector<std::pair<ShareAddress, std::string>> out;
    std::istringstream in{std::string(proc_mounts)};
    for (std::string line; std::getline(in, line);) {
        std::istringstream l(line);
        std::string device, point, type;
        if (!(l >> device >> point >> type) || (type != "cifs" && type != "smb3")) continue;
        if (const auto a = ParseShareAddress(Unspace(device)); a && !a->share.empty()) {
            ShareAddress root = a->Root();
            root.user.clear(), root.domain.clear();
            out.emplace_back(root, Unspace(point));
        }
    }
    return out;
}

std::optional<ShareAddress> FromGvfsName(std::string_view name) {
    if (!name.starts_with("smb-share:")) return std::nullopt;
    ShareAddress a;
    std::string kv;
    const std::string rest(name.substr(10));
    for (size_t at = 0; at <= rest.size();) {
        const size_t end = std::min(rest.find(',', at), rest.size());
        kv = rest.substr(at, end - at);
        at = end + 1;
        const size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = kv.substr(0, eq), value = UrlUnescape(kv.substr(eq + 1));
        if (key == "server") a.server = value;
        else if (key == "share") a.share = value;
        else if (key == "port") a.port = std::atoi(value.c_str());
    }
    if (a.server.empty() || a.share.empty()) return std::nullopt;
    if (a.port == 445) a.port = 0;
    return a;
}

std::string KioFuseUrl(const ShareAddress &a, const ShareLogin &login) {
    std::string url = "smb://";
    if (!login.Guest()) {
        if (!login.domain.empty()) url += UrlEscape(login.domain, false) + ";";
        url += UrlEscape(login.user, false);
        if (!login.password.empty()) url += ":" + UrlEscape(login.password, false);
        url += "@";
    }
    ShareAddress plain = a;
    plain.user.clear(), plain.domain.clear();
    return url + plain.Url().substr(6);
}

ShareError KioFuseError(std::string_view text, bool guest) {
    const std::string w = Lower(text);
    if (Has(w, {"serviceunknown", "service_unknown", "not provided by any .service", "name has no owner", "no such interface", "unknown method"}))
        return ShareError::Unavailable;
    if (Has(w, {"permission denied", "operation not permitted", "access denied", "logon failure", "authentication", "login"}))
        return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    if (Has(w, {"no such file", "does not exist", "not found"})) return ShareError::NoShare;
    if (Has(w, {"timed out", "timeout", "noreply", "no reply"})) return ShareError::TimedOut;
    if (Has(w, {"unreachable", "connection refused", "no route", "unknown host", "name or service not known", "could not connect"}))
        return ShareError::Unreachable;
    // KIO, without a password dialog to ask with, ends a share that wants a login with EIO
    if (Has(w, {"input/output error"})) return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    return ShareError::Failed;
}

std::string GdbusString(std::string_view out) {
    const size_t a = out.find('\'');
    if (a == std::string::npos) return "";
    const size_t b = out.find('\'', a + 1);
    if (b == std::string::npos) return "";
    return std::string(out.substr(a + 1, b - a - 1));
}

ShareError GioError(std::string_view text, bool guest) {
    const std::string w = Lower(text);
    if (Has(w, {"password", "permission denied", "access denied", "logon failure", "authentication"}))
        return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    if (Has(w, {"no such file", "not found", "bad network name", "doesn't exist", "does not exist"})) return ShareError::NoShare;
    if (Has(w, {"timed out", "timeout"})) return ShareError::TimedOut;
    if (Has(w, {"unreachable", "connection refused", "no route", "failed to retrieve share list", "unknown host"})) return ShareError::Unreachable;
    return ShareError::Failed;
}

} // namespace infinity::core::shares
