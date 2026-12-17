#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace infinity::core::system {

// SHA-256 (FIPS 180-4), fed in pieces: what checks every download against its pinned hash.
class Sha256 {
  public:
    Sha256();
    void Update(const void *data, size_t size);
    std::array<uint8_t, 32> Final();
    std::string FinalHex(); // lower-case

  private:
    void Block(const uint8_t *p);
    std::array<uint32_t, 8> h_;
    std::array<uint8_t, 64> buffer_{};
    size_t buffered_ = 0;
    uint64_t length_ = 0;
};

} // namespace infinity::core::system
