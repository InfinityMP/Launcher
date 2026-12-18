#include "core/shares/SecretStore.h"

#include <cstdint>
#include <cstdio>
#include <system_error>
#include <vector>

#include "core/platform/Paths.h"

// npln's platform layer (third_party/npln/plat.h, plat_secret_win.c / plat_secret_posix.c)
extern "C" {
int plat_secret_set(const char *path, const char *purpose, const void *data, size_t n);
long plat_secret_get(const char *path, const char *purpose, void *out, size_t cap);
void plat_secret_clear(const char *path);
}

namespace infinity::core::shares {

namespace fs = std::filesystem;

namespace {

constexpr const char *kPurpose = "infinity-launcher network share";

} // namespace

std::optional<std::string> SessionSecrets::Get(const std::string &key) {
    std::lock_guard lock(mutex_);
    const auto it = secrets_.find(key);
    if (it == secrets_.end()) return std::nullopt;
    return it->second;
}

bool SessionSecrets::Put(const std::string &key, const std::string &secret) {
    std::lock_guard lock(mutex_);
    secrets_[key] = secret;
    return true;
}

void SessionSecrets::Erase(const std::string &key) {
    std::lock_guard lock(mutex_);
    secrets_.erase(key);
}

// A file named by the key's hash (FNV-1a): nothing of the key shows in the name.
fs::path SystemSecrets::File(const std::string &key) const {
    uint64_t h = 1469598103934665603ull;
    for (const char c : key) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.secret", static_cast<unsigned long long>(h));
    return dir_ / name;
}

std::optional<std::string> SystemSecrets::Get(const std::string &key) {
    std::vector<char> out(4096);
    const std::string path = platform::ToUtf8(File(key));
    const long n = plat_secret_get(path.c_str(), kPurpose, out.data(), out.size());
    if (n < 0) return std::nullopt;
    // the key is kept in front of the password: a hash that two keys share never gives one the other's
    const std::string all(out.data(), static_cast<size_t>(n));
    const size_t nl = all.find('\n');
    if (nl == std::string::npos || all.substr(0, nl) != key) return std::nullopt;
    return all.substr(nl + 1);
}

bool SystemSecrets::Put(const std::string &key, const std::string &secret) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const std::string path = platform::ToUtf8(File(key)), data = key + "\n" + secret;
    return plat_secret_set(path.c_str(), kPurpose, data.data(), data.size()) != 0;
}

void SystemSecrets::Erase(const std::string &key) {
    const std::string path = platform::ToUtf8(File(key));
    plat_secret_clear(path.c_str());
}

std::unique_ptr<ISecretStore> MakeShareSecrets([[maybe_unused]] const fs::path &dir) {
#if defined(_WIN32)
    return std::make_unique<SystemSecrets>(dir);
#else
    return std::make_unique<SessionSecrets>();
#endif
}

} // namespace infinity::core::shares
