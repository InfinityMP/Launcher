#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace infinity::core::shares {

// Where passwords are kept, by a key that names what they open. Never a plain file the launcher writes.
class ISecretStore {
  public:
    virtual ~ISecretStore() = default;
    // They outlive the launcher (kept by the system); false: only until it closes.
    virtual bool Lasting() const = 0;
    virtual std::optional<std::string> Get(const std::string &key) = 0;
    virtual bool Put(const std::string &key, const std::string &secret) = 0;
    virtual void Erase(const std::string &key) = 0;
};

// Kept in memory, for this run of the launcher only.
class SessionSecrets final : public ISecretStore {
  public:
    bool Lasting() const override { return false; }
    std::optional<std::string> Get(const std::string &key) override;
    bool Put(const std::string &key, const std::string &secret) override;
    void Erase(const std::string &key) override;

  private:
    std::mutex mutex_;
    std::map<std::string, std::string> secrets_;
};

// The system's protected store, through the npln core's plat_secret (what the launcher's own account key uses):
// Windows' data protection API, a file per key under dir that only this user on this computer can read.
class SystemSecrets final : public ISecretStore {
  public:
    // purpose: what the secrets are for (a file made for another purpose is not read).
    explicit SystemSecrets(std::filesystem::path dir, std::string purpose = "infinity-launcher network share")
        : dir_(std::move(dir)), purpose_(std::move(purpose)) {}
    bool Lasting() const override { return true; }
    std::optional<std::string> Get(const std::string &key) override;
    bool Put(const std::string &key, const std::string &secret) override;
    void Erase(const std::string &key) override;

  private:
    std::filesystem::path File(const std::string &key) const;
    std::filesystem::path dir_;
    std::string purpose_;
};

// The store share passwords go to here: the system's on Windows; elsewhere the session's (plat_secret has no
// keyring on Linux, only a plain file, and Steam's Game Mode has no keyring prompt to unlock one).
std::unique_ptr<ISecretStore> MakeShareSecrets(const std::filesystem::path &dir);

} // namespace infinity::core::shares
