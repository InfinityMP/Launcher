#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace infinity::core::settings {

// The launcher's own choices (its language, its size, the services it talks to), each by its key. A key never set
// reads as "".
class ISettings {
  public:
    virtual ~ISettings() = default;
    virtual std::string Get(std::string_view key) const = 0;
    // Kept at once; "" takes the key away.
    virtual void Set(std::string_view key, const std::string &value) = 0;
};

// settings.json: one object of strings, read when made, written whole at each Set (what another key holds is kept).
class JsonSettingsFile final : public ISettings {
  public:
    explicit JsonSettingsFile(std::filesystem::path file);
    std::string Get(std::string_view key) const override;
    void Set(std::string_view key, const std::string &value) override;

    // The text written for these values (tests).
    static std::string Write(const std::map<std::string, std::string, std::less<>> &values);

  private:
    std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::map<std::string, std::string, std::less<>> values_;
};

} // namespace infinity::core::settings
