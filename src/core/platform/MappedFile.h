#pragma once

#include <cstddef>
#include <filesystem>
#include <string_view>

namespace infinity::core::platform {

// A file read where it lies: the system brings in the pieces that are looked at, and takes them back when memory is short.
// For large files of which little is read. Empty when it cannot be opened, or has nothing in it.
class MappedFile {
  public:
    MappedFile() = default;
    explicit MappedFile(const std::filesystem::path &file);
    ~MappedFile();
    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;

    std::string_view Bytes() const { return {static_cast<const char *>(data_), size_}; }

  private:
    void *data_ = nullptr;
    size_t size_ = 0;
};

} // namespace infinity::core::platform
