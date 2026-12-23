#pragma once

#include <map>
#include <string>
#include <string_view>

#include "core/settings/Settings.h"

namespace infinity::core::online {

// The services the launcher talks to: the Identity Provider (accounts, friends) and the Beholder (each game's server
// list). Infinity's own by default; another (a community's) when the player sets one in Settings > Advanced.
inline constexpr std::string_view kOfficialIdentity = "https://id.infinitymp.dev";
inline constexpr std::string_view kOfficialBeholder = "https://beholder.infinitymp.dev";
// Their former addresses (the same services): one a setting still holds is Infinity's own, read as today's.
inline constexpr std::string_view kFormerIdentity = "https://id.anarqz.dev";
inline constexpr std::string_view kFormerBeholder = "https://beholder.anarqz.dev";

// A service's address as the player typed it, made an origin: "id.example.org/" -> "https://id.example.org"; a path
// kept ("https://host/beholder"); "" when it is not one (no host, a scheme other than http(s), spaces).
std::string NormalizeServiceUrl(std::string_view typed);
// Official: exactly Infinity's own host (https, no other port), today's or its former one. A trust statement signed by Infinity's root key will
// replace this exact-host check.
bool IsOfficialIdentity(std::string_view url);
bool IsOfficialBeholder(std::string_view url);

class IEndpoints {
  public:
    virtual ~IEndpoints() = default;
    virtual std::string Identity() const = 0;
    virtual std::string Beholder() const = 0;
    // Kept for the next start ("" or the official one: back to Infinity's). false when it is not an address.
    virtual bool SetIdentity(std::string_view url) = 0;
    virtual bool SetBeholder(std::string_view url) = 0;
    // The player's file drive (drive/FileDrive.h): its drive.json's address, "" none. false when it is not an address.
    virtual std::string FileDrive() const { return ""; }
    virtual bool SetFileDrive(std::string_view /*url*/) { return false; }
};

// What a game on the Infinity SDK is told of them, as its environment: those that are not Infinity's own, which it knows.
std::map<std::string, std::string> SdkEnvironment(const IEndpoints &endpoints);

// The player's choices in settings ("identity_url", "beholder_url"). The Identity Provider in use is read once, at
// the start: signing in against another one needs the launcher started again. INFINITY_IDENTITY and INFINITY_BEHOLDER win
// (tests, and the launcher run on the Infinity SDK's network of one computer).
class SettingsEndpoints final : public IEndpoints {
  public:
    explicit SettingsEndpoints(settings::ISettings &settings);
    std::string Identity() const override { return identity_; }
    std::string Beholder() const override;
    bool SetIdentity(std::string_view url) override;
    bool SetBeholder(std::string_view url) override;
    std::string FileDrive() const override; // "file_drive"; INFINITY_FILE_DRIVE wins (tests)
    bool SetFileDrive(std::string_view url) override;

  private:
    settings::ISettings &settings_;
    std::string identity_; // the one this run signs in with
};

} // namespace infinity::core::online
