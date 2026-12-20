#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace infinity::core::system {

struct DownloadRequest {
    std::string url;                    // https only
    std::filesystem::path destination;  // the final file; "<destination>.part" while it comes
    uint64_t expected_size = 0;         // 0: unknown (then no size check)
    std::string expected_sha256;        // lower-case hex; "" none (refused for anything the launcher runs)
    bool allow_http = false;            // an http:// url too: the player's own file drive, on their network
};

struct DownloadResult {
    enum class Status { Done, Cancelled, Network, HttpError, SizeMismatch, HashMismatch, Disk };
    Status status = Status::Network;
    int http_status = 0;
    std::string error;                  // for the log
    bool Ok() const { return status == Status::Done; }
};

struct DownloadProgress {
    uint64_t received = 0, total = 0;   // total 0: unknown
    double bytes_per_second = 0;
};

// Downloads one file, resuming a ".part" a previous run left (HTTP Range), then checks its size and SHA-256 before
// renaming it into place. A file that fails the check is deleted, never kept. Blocking; call from a worker.
class IDownloader {
  public:
    virtual ~IDownloader() = default;
    using ProgressHandler = std::function<void(const DownloadProgress &)>;
    virtual DownloadResult Download(const DownloadRequest &request, const ProgressHandler &on_progress,
                                    const std::atomic<bool> &cancel) = 0;
};

// The SHA-256 of a file as lower-case hex; "" when it cannot be read.
std::string Sha256File(const std::filesystem::path &file);

} // namespace infinity::core::system
