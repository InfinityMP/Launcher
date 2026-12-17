#include "core/i18n/Languages.h"

#include <algorithm>
#include <cctype>

namespace infinity::core::i18n {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// "pt_BR.UTF-8" -> "pt-br"
std::string Normal(std::string_view locale) {
    std::string out = Lower(locale.substr(0, locale.find_first_of(".@")));
    std::replace(out.begin(), out.end(), '_', '-');
    return out;
}

// The regional catalog a locale belongs to, when the language has more than one.
std::string Regional(const std::string &locale) {
    const std::string lang = locale.substr(0, locale.find('-'));
    const std::string rest = locale.size() > lang.size() ? locale.substr(lang.size() + 1) : "";
    if (lang == "zh") {
        // Traditional: Taiwan, Hong Kong, Macau, or written as Hant; else Simplified
        if (rest.find("hant") != std::string::npos || rest == "tw" || rest == "hk" || rest == "mo") return "zh-hant";
        return "zh-hans";
    }
    if (lang == "pt") return rest == "br" ? "pt-br" : "pt";
    if (lang == "es") {
        // Spain (and no region) is Spain's Spanish; any other region, Latin America's
        if (rest.empty() || rest == "es") return "es";
        return "es-419";
    }
    return "";
}

} // namespace

std::string MatchLocale(const std::vector<std::string> &preferred, const std::vector<std::string> &available) {
    auto find = [&](const std::string &want) -> std::optional<std::string> {
        for (const std::string &a : available)
            if (Lower(a) == want) return a;
        return std::nullopt;
    };
    for (const std::string &raw : preferred) {
        const std::string locale = Normal(raw);
        if (locale.empty()) continue;
        if (auto exact = find(locale)) return *exact;
        if (const std::string regional = Regional(locale); !regional.empty())
            if (auto r = find(regional)) return *r;
        if (auto lang = find(locale.substr(0, locale.find('-')))) return *lang;
    }
    return "en";
}

} // namespace infinity::core::i18n
