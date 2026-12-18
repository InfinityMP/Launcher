#include "core/shares/ShareAddress.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace infinity::core::shares {

namespace {

bool IsSep(char c) { return c == '/' || c == '\\'; }

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Trim(std::string_view text) {
    size_t a = 0, b = text.size();
    while (a < b && (text[a] == ' ' || text[a] == '"' || text[a] == '\'' || text[a] == '\t')) a++;
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '"' || text[b - 1] == '\'' || text[b - 1] == '\t' || text[b - 1] == '\r' || text[b - 1] == '\n')) b--;
    return std::string(text.substr(a, b - a));
}

// "a/b\c/" -> {"a", "b", "c"}
std::vector<std::string> Steps(std::string_view text) {
    std::vector<std::string> out;
    std::string at;
    for (const char c : text) {
        if (IsSep(c)) {
            if (!at.empty()) out.push_back(std::move(at));
            at.clear();
        } else {
            at += c;
        }
    }
    if (!at.empty()) out.push_back(std::move(at));
    return out;
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "1".."65535"; 0 for anything else
int PortOf(std::string_view s) {
    if (s.empty() || s.size() > 5) return 0;
    int v = 0;
    for (const char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return 0;
        v = v * 10 + (c - '0');
    }
    return v >= 1 && v <= 65535 ? v : 0;
}

bool IsIpv6(std::string_view s) { return std::count(s.begin(), s.end(), ':') >= 2; }

} // namespace

std::string UrlEscape(std::string_view s, bool keep_slash) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '$' || (keep_slash && c == '/')) out += ch;
        else out += '%', out += hex[c >> 4], out += hex[c & 15];
    }
    return out;
}

std::string UrlUnescape(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && HexValue(s[i + 1]) >= 0 && HexValue(s[i + 2]) >= 0) {
            out += static_cast<char>(HexValue(s[i + 1]) * 16 + HexValue(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

bool ValidServer(std::string_view server) {
    if (server.empty() || server.size() > 253) return false;
    if (IsIpv6(server)) return std::all_of(server.begin(), server.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) || c == ':' || c == '.' || c == '%'; });
    if (!std::isalnum(static_cast<unsigned char>(server[0]))) return false;
    return std::all_of(server.begin(), server.end(), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return std::isalnum(u) || c == '-' || c == '_' || c == '.' || u >= 0x80; // a name in another script, as Windows allows
    });
}

std::string ShareAddress::Host() const {
    std::string host = IsIpv6(server) ? "[" + server + "]" : server;
    if (port > 0 && port != 445) host += ":" + std::to_string(port);
    return host;
}

std::string ShareAddress::Url(bool with_user) const {
    std::string url = "smb://";
    if (with_user && !user.empty()) {
        if (!domain.empty()) url += UrlEscape(domain, false) + ";";
        url += UrlEscape(user, false) + "@";
    }
    url += Host();
    if (!share.empty()) url += "/" + UrlEscape(share, false);
    if (!share.empty() && !folder.empty()) url += "/" + UrlEscape(folder, true);
    return url;
}

std::string ShareAddress::Unc() const {
    std::string unc = "\\\\" + server;
    if (!share.empty()) unc += "\\" + share;
    if (!share.empty() && !folder.empty()) {
        std::string r = folder;
        std::replace(r.begin(), r.end(), '/', '\\');
        unc += "\\" + r;
    }
    return unc;
}

ShareAddress ShareAddress::Root() const {
    ShareAddress r = *this;
    r.folder.clear();
    return r;
}

bool ShareAddress::SameShare(const ShareAddress &o) const { return Key() == o.Key(); }

std::string ShareAddress::Key() const {
    return Lower(server) + ":" + std::to_string(port > 0 ? port : 445) + "/" + Lower(share);
}

std::optional<ShareAddress> ParseShareAddress(std::string_view text, std::string *password, bool bare) {
    std::string t = Trim(text);
    bool url = false;
    if (Lower(t.substr(0, 6)) == "smb://") t = t.substr(6), url = true;
    else if (Lower(t.substr(0, 6)) == "smb:\\\\") t = t.substr(6), url = true;
    else if (t.size() > 2 && IsSep(t[0]) && IsSep(t[1])) t = t.substr(2);
    else if (!bare || t.empty() || IsSep(t[0])) return std::nullopt;
    // the authority: up to the first separator
    size_t end = 0;
    while (end < t.size() && !IsSep(t[end])) end++;
    std::string authority = t.substr(0, end);
    const std::string rest = t.substr(end);
    ShareAddress a;
    std::string secret;
    if (const size_t at = authority.rfind('@'); at != std::string::npos) { // "user@server" in a UNC path too, as people paste it
        std::string info = authority.substr(0, at);
        authority = authority.substr(at + 1);
        if (const size_t colon = info.find(':'); colon != std::string::npos) secret = UrlUnescape(info.substr(colon + 1)), info = info.substr(0, colon);
        if (const size_t semi = info.find(';'); semi != std::string::npos) a.domain = UrlUnescape(info.substr(0, semi)), info = info.substr(semi + 1);
        a.user = UrlUnescape(info);
    }
    // the host and its port: "[v6]:port", "name:port", or a bare IPv6 address
    if (!authority.empty() && authority[0] == '[') {
        const size_t close = authority.find(']');
        if (close == std::string::npos) return std::nullopt;
        a.server = authority.substr(1, close - 1);
        const std::string after = authority.substr(close + 1);
        if (!after.empty()) {
            if (after[0] != ':' || !(a.port = PortOf(after.substr(1)))) return std::nullopt;
        }
    } else if (IsIpv6(authority)) {
        a.server = authority;
    } else if (const size_t colon = authority.rfind(':'); colon != std::string::npos) {
        a.server = authority.substr(0, colon);
        if (!(a.port = PortOf(authority.substr(colon + 1)))) return std::nullopt;
    } else {
        a.server = authority;
    }
    if (url) a.server = UrlUnescape(a.server);
    if (!ValidServer(a.server)) return std::nullopt;
    if (a.port == 445) a.port = 0;
    std::vector<std::string> steps = Steps(rest);
    if (url)
        for (std::string &s : steps) s = UrlUnescape(s);
    if (!steps.empty()) a.share = steps[0];
    for (size_t i = 1; i < steps.size(); ++i) a.folder += (a.folder.empty() ? "" : "/") + steps[i];
    if (a.user.empty()) a.domain.clear();
    if (password) *password = secret;
    return a;
}

FormProblem CheckForm(const ShareForm &f) {
    const std::string server = Trim(f.server);
    if (server.empty()) return FormProblem::NoServer;
    if (!ValidServer(server)) return FormProblem::BadServer;
    if (!Trim(f.port).empty() && !PortOf(Trim(f.port))) return FormProblem::BadPort;
    const std::string share = Trim(f.share);
    if (std::any_of(share.begin(), share.end(), IsSep)) return FormProblem::BadShare;
    if (f.auth && Trim(f.user).empty()) return FormProblem::NoUser;
    return FormProblem::None;
}

bool SpreadAddress(ShareForm &f) {
    const std::string typed = Trim(f.server);
    const bool whole = typed.find_first_of("/\\@") != std::string::npos || Lower(typed).starts_with("smb:") ||
                       (!IsIpv6(typed) && typed.find(':') != std::string::npos) || typed.starts_with("[");
    if (!whole) return false;
    std::string password;
    const auto a = ParseShareAddress(typed, &password, true);
    if (!a) return false;
    f.server = a->server;
    if (!a->share.empty()) f.share = a->share, f.folder = a->folder;
    if (a->port > 0) f.port = std::to_string(a->port);
    if (!a->user.empty()) {
        f.auth = true;
        f.user = a->user, f.domain = a->domain;
        if (!password.empty()) f.password = password;
    }
    return true;
}

ShareAddress FormAddress(const ShareForm &f) {
    ShareAddress a;
    a.server = Trim(f.server);
    a.share = Trim(f.share);
    for (const std::string &s : Steps(Trim(f.folder))) a.folder += (a.folder.empty() ? "" : "/") + s;
    a.port = PortOf(Trim(f.port));
    if (a.port == 445) a.port = 0;
    if (f.auth) a.user = Trim(f.user), a.domain = Trim(f.domain);
    // "DOMAIN\user" typed in the user's field
    if (const size_t at = a.user.find('\\'); at != std::string::npos && a.domain.empty()) a.domain = a.user.substr(0, at), a.user = a.user.substr(at + 1);
    return a;
}

ShareLogin FormLogin(const ShareForm &f) {
    const ShareAddress a = FormAddress(f);
    ShareLogin l;
    if (a.user.empty()) return l;
    l.user = a.user, l.domain = a.domain, l.password = f.password;
    return l;
}

ShareForm FormFor(const ShareAddress &a) {
    ShareForm f;
    f.server = a.server, f.share = a.share, f.folder = a.folder;
    f.port = a.port > 0 ? std::to_string(a.port) : "";
    f.auth = !a.user.empty();
    f.user = a.user, f.domain = a.domain;
    return f;
}

} // namespace infinity::core::shares
