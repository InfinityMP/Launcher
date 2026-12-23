#include "core/online/Untrusted.h"

#include <algorithm>
#include <cctype>

namespace infinity::core::online {

namespace {

constexpr std::string_view kRoom = ".code.infinity.invalid";
constexpr size_t kCode = 9, kMaxId = 64, kMaxAddress = 200;

bool Alnum(char ch) {
    const auto c = static_cast<unsigned char>(ch);
    return c < 0x80 && std::isalnum(c);
}

// An address's host, "" when it is none a game may be given (a scheme other than http(s), odd characters).
std::string_view HostOf(std::string_view address) {
    const size_t scheme = address.starts_with("https://") ? 8 : address.starts_with("http://") ? 7 : 0;
    const auto plain = [](char c) { return Alnum(c) || std::string_view(":/._~?=&%[]-").find(c) != std::string_view::npos; };
    if (!scheme || address.size() > kMaxAddress || !std::all_of(address.begin(), address.end(), plain)) return {};
    address.remove_prefix(scheme);
    return address.substr(0, address.find_first_of("/?"));
}

} // namespace

std::string CleanText(std::string text, size_t most) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x20 || c == 0x7F) continue;
        if (c == 0xC2 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) < 0xA0) { // U+0080 to U+009F
            ++i;
            continue;
        }
        out += text[i];
    }
    if (out.size() > most) {
        size_t n = most;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;
        out.resize(n);
    }
    const size_t from = out.find_first_not_of(' '), to = out.find_last_not_of(' ');
    return from == std::string::npos ? "" : out.substr(from, to - from + 1);
}

std::string UrlPart(std::string_view text) {
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (Alnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') out += ch;
        else out += '%', out += kHex[c >> 4], out += kHex[c & 15];
    }
    return out;
}

bool IsPlace(std::string_view place) {
    if (place.find("://") != std::string_view::npos) {
        const std::string_view host = HostOf(place);
        return !host.empty() && !host.ends_with(".invalid");
    }
    return !place.empty() && place.size() <= kMaxId && std::all_of(place.begin(), place.end(), [](char c) { return Alnum(c) || c == '-' || c == '_'; });
}

std::string PlaceAt(std::string_view address) {
    while (address.ends_with('/')) address.remove_suffix(1);
    const std::string_view host = HostOf(address);
    if (!host.ends_with(kRoom)) return IsPlace(address) && !host.empty() ? std::string(address) : "";
    std::string code(host.substr(0, host.size() - kRoom.size()));
    if (code.size() != kCode || !IsPlace(code)) return "";
    std::transform(code.begin(), code.end(), code.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return code;
}

} // namespace infinity::core::online