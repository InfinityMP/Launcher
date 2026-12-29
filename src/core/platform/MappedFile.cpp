#include "core/platform/MappedFile.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace infinity::core::platform {

#ifdef _WIN32

MappedFile::MappedFile(const std::filesystem::path &file) {
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(handle, &size) && size.QuadPart > 0)
        if (const HANDLE mapping = CreateFileMappingW(handle, nullptr, PAGE_READONLY, 0, 0, nullptr)) {
            data_ = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0); // it holds the file and the mapping by itself
            if (data_) size_ = static_cast<size_t>(size.QuadPart);
            CloseHandle(mapping);
        }
    CloseHandle(handle);
}

MappedFile::~MappedFile() {
    if (data_) UnmapViewOfFile(data_);
}

#else

MappedFile::MappedFile(const std::filesystem::path &file) {
    const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    struct stat info {};
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0) {
        void *const at = mmap(nullptr, static_cast<size_t>(info.st_size), PROT_READ, MAP_PRIVATE, fd, 0); // it holds the file by itself
        if (at != MAP_FAILED) data_ = at, size_ = static_cast<size_t>(info.st_size);
    }
    close(fd);
}

MappedFile::~MappedFile() {
    if (data_) munmap(data_, size_);
}

#endif

} // namespace infinity::core::platform
