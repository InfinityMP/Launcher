#include "core/online/Endpoints.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "core/drive/FileDrive.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"

namespace infinity::core::online {

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::string NormalizeServiceUrl(std::string_view typed) {
    std::string url(typed);
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
    if (url.empty() || std::any_of(url.begin(), url.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; })) return "";
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) url = "https://" + url;
    else if (const std::string s = Lower(url.substr(0, scheme)); s != "https" && s != "http") return "";
    else url = s + url.substr(scheme);
    while (url.size() > 8 && url.back() == '/') url.pop_back();
    const size_t host = url.find("://") + 3;
    const size_t end = url.find_first_of("/?#", host);
    std::string authority = url.substr(host, end == std::string::npos ? std::string::npos : end - host);
    if (authority.empty() || authority.find('@') != std::string::npos) return "";
    return url.substr(0, host) + Lower(authority) + (end == std::string::npos ? "" : url.substr(end));
}

std::string_view OfficialIdentity() { return platform::Candidate() ? kPreviewIdentity : kOfficialIdentity; }
std::string_view OfficialBeholder() { return platform::Candidate() ? kPreviewBeholder : kOfficialBeholder; }

bool GamesKnowIdentity(std::string_view url) {
    const std::string u = NormalizeServiceUrl(url);
    return u == kOfficialIdentity || u == kFormerIdentity;
}
bool GamesKnowBeholder(std::string_view url) {
    const std::string u = NormalizeServiceUrl(url);
    return u == kOfficialBeholder || u == kFormerBeholder;
}

bool OnInfinitysDomain(std::string_view url) {
    const std::string u = NormalizeServiceUrl(url);
    const auto domain = [](std::string_view service) { return service.substr(service.find('.')); }; // ".example.org" of "https://id.example.org"
    return u.starts_with("https://") && (u.ends_with(domain(kOfficialIdentity)) || u.ends_with(domain(kFormerIdentity)));
}

bool IsOfficialIdentity(std::string_view url) { return platform::Candidate() ? NormalizeServiceUrl(url) == kPreviewIdentity : GamesKnowIdentity(url); }
bool IsOfficialBeholder(std::string_view url) { return platform::Candidate() ? NormalizeServiceUrl(url) == kPreviewBeholder : GamesKnowBeholder(url); }

std::map<std::string, std::string> SdkEnvironment(const IEndpoints &endpoints) {
    std::map<std::string, std::string> env;
    if (const std::string identity = endpoints.Identity(); !GamesKnowIdentity(identity)) env["INFINITY_IDENTITY"] = identity;
    if (const std::string beholder = endpoints.Beholder(); !GamesKnowBeholder(beholder)) env["INFINITY_BEHOLDER"] = beholder;
    if (platform::Candidate()) env["INFINITY_ACCOUNTS_DIR"] = platform::AccountsDir();
    return env;
}

SettingsEndpoints::SettingsEndpoints(settings::ISettings &settings) : settings_(settings) {
    identity_ = NormalizeServiceUrl(settings_.Get("identity_url"));
    if (identity_ == kFormerIdentity) identity_.clear(); // Infinity's own, at its former address
    if (const char *forced = std::getenv("INFINITY_IDENTITY"); forced && *forced) identity_ = forced;
    if (identity_.empty()) identity_ = std::string(OfficialIdentity());
}

std::string SettingsEndpoints::Beholder() const {
    if (const char *forced = std::getenv("INFINITY_BEHOLDER"); forced && *forced) return forced;
    const std::string chosen = NormalizeServiceUrl(settings_.Get("beholder_url"));
    return chosen.empty() || chosen == kFormerBeholder ? std::string(OfficialBeholder()) : chosen;
}

bool SettingsEndpoints::SetIdentity(std::string_view url) {
    const std::string normal = url.empty() ? std::string(OfficialIdentity()) : NormalizeServiceUrl(url);
    if (normal.empty()) return false;
    settings_.Set("identity_url", IsOfficialIdentity(normal) ? "" : normal);
    return true;
}

bool SettingsEndpoints::SetBeholder(std::string_view url) {
    const std::string normal = url.empty() ? std::string(OfficialBeholder()) : NormalizeServiceUrl(url);
    if (normal.empty()) return false;
    settings_.Set("beholder_url", IsOfficialBeholder(normal) ? "" : normal);
    return true;
}

std::string SettingsEndpoints::FileDrive() const {
    if (const char *forced = std::getenv("INFINITY_FILE_DRIVE"); forced && *forced) return drive::DriveAddress(forced);
    return drive::DriveAddress(settings_.Get("file_drive"));
}

bool SettingsEndpoints::SetFileDrive(std::string_view url) {
    const std::string normal = drive::DriveAddress(url);
    if (normal.empty() && !url.empty()) return false;
    settings_.Set("file_drive", normal);
    return true;
}

} // namespace infinity::core::online