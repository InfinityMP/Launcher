#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace infinity::core::system {

// MD5 (RFC 1321), fed in pieces. Not a security check: GameBanana gives a file's MD5 and nothing stronger, so a mod
// downloaded from there is compared against it to catch a broken or truncated download.
class Md5 {
  public:
    Md5();
    void Update(const void *data, size_t size);
    std::array<uint8_t, 16> Final();
    std::string FinalHex(); // lower-case

  private:
    void Block(const uint8_t *p);
    std::array<uint32_t, 4> h_;
    std::array<uint8_t, 64> buffer_{};
    size_t buffered_ = 0;
    uint64_t length_ = 0;
};

// The MD5 of a file as lower-case hex; "" when it cannot be read.
std::string Md5File(const std::filesystem::path &file);

} // namespace infinity::core::system
