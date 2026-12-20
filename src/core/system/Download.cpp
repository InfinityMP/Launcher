#include "core/system/Download.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <system_error>
#include <vector>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/HttpDownloader.h"
#include "core/system/HttpStream.h"
#include "core/system/Sha256.h"

namespace infinity::core::system {

namespace fs = std::filesystem;
namespace platform = core::platform;
namespace log = core::log;

std::string Sha256File(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    Sha256 sha;
    std::vector<char> buffer(1 << 20);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        if (in.gcount() > 0) sha.Update(buffer.data(), static_cast<size_t>(in.gcount()));
    }
    if (in.bad()) return {};
    return sha.FinalHex();
}

namespace {

struct FileCloser {
    void operator()(std::FILE *f) const { std::fclose(f); }
};

std::FILE *Open(const fs::path &p, bool append) {
#if defined(_WIN32)
    return _wfopen(p.c_str(), append ? L"ab" : L"wb");
#else
    return std::fopen(p.c_str(), append ? "ab" : "wb");
#endif
}

// The finished file against what was pinned: a mismatch deletes it.
DownloadResult Verify(const DownloadRequest &request, const fs::path &part) {
    DownloadResult result;
    std::error_code ec;
    const uint64_t size = fs::file_size(part, ec);
    if (request.expected_size && size != request.expected_size) {
        fs::remove(part, ec);
        result.status = DownloadResult::Status::SizeMismatch;
        result.error = "size " + std::to_string(size) + ", pinned " + std::to_string(request.expected_size);
        return result;
    }
    if (!request.expected_sha256.empty()) {
        const std::string sha = Sha256File(part);
        if (sha != request.expected_sha256) {
            fs::remove(part, ec);
            result.status = DownloadResult::Status::HashMismatch;
            result.error = "SHA-256 " + sha + ", pinned " + request.expected_sha256;
            return result;
        }
    }
    fs::remove(request.destination, ec);
    fs::rename(part, request.destination, ec);
    if (ec) {
        result.status = DownloadResult::Status::Disk;
        result.error = ec.message();
        return result;
    }
    result.status = DownloadResult::Status::Done;
    return result;
}

} // namespace

DownloadResult HttpDownloader::Download(const DownloadRequest &request, const ProgressHandler &on_progress, const std::atomic<bool> &cancel) {
    DownloadResult result;
    std::error_code ec;
    fs::create_directories(request.destination.parent_path(), ec);

    // already there and right (a download finished before the setup that followed it failed)
    if (fs::exists(request.destination, ec) && !request.expected_sha256.empty() &&
        (!request.expected_size || fs::file_size(request.destination, ec) == request.expected_size) &&
        Sha256File(request.destination) == request.expected_sha256) {
        result.status = DownloadResult::Status::Done;
        return result;
    }

    fs::path part = request.destination;
    part += ".part";
    uint64_t have = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
    if (request.expected_size && have > request.expected_size) fs::remove(part, ec), have = 0;
    if (request.expected_size && have == request.expected_size) return Verify(request, part);

    std::unique_ptr<std::FILE, FileCloser> out;
    DownloadProgress progress;
    progress.received = have;
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t fresh = 0;
    auto last_report = t0;
    bool disk_error = false;

    HttpStreamHandlers handlers;
    handlers.allow_http = request.allow_http;
    handlers.on_response = [&](int status, uint64_t length) {
        if (status == 206) {
            out.reset(Open(part, true));
            progress.total = have + length;
        } else if (status == 200) { // the server sends it all: start over
            have = 0, progress.received = 0;
            out.reset(Open(part, false));
            progress.total = length;
        } else {
            return false;
        }
        if (request.expected_size) progress.total = request.expected_size;
        if (!out) disk_error = true;
        return out != nullptr;
    };
    handlers.on_data = [&](const char *data, size_t size) {
        if (cancel.load()) return false;
        if (std::fwrite(data, 1, size, out.get()) != size) {
            disk_error = true;
            return false;
        }
        progress.received += size, fresh += size;
        const auto now = std::chrono::steady_clock::now();
        if (on_progress && now - last_report > std::chrono::milliseconds(100)) {
            last_report = now;
            const double seconds = std::chrono::duration<double>(now - t0).count();
            progress.bytes_per_second = seconds > 0 ? static_cast<double>(fresh) / seconds : 0;
            on_progress(progress);
        }
        return true;
    };

    log::Info("download: {} ({} bytes here already)", request.url, have);
    const HttpStreamResult http = HttpGetStream(request.url, have, handlers);
    out.reset(); // closes the .part, kept for the next try
    result.http_status = http.status;
    if (cancel.load()) {
        result.status = DownloadResult::Status::Cancelled;
        return result;
    }
    if (disk_error) {
        result.status = DownloadResult::Status::Disk;
        result.error = "cannot write " + platform::ToUtf8(part);
        return result;
    }
    if (http.status == 0) {
        result.status = DownloadResult::Status::Network;
        result.error = http.error;
        return result;
    }
    if (http.status == 416 && have) { // asked past the end: the .part was whole already
        return Verify(request, part);
    }
    if (http.status != 200 && http.status != 206) {
        result.status = DownloadResult::Status::HttpError;
        result.error = "HTTP " + std::to_string(http.status);
        return result;
    }
    if (on_progress) on_progress(progress);
    result = Verify(request, part);
    result.http_status = http.status;
    if (!result.Ok()) log::Warning("download: {} refused: {}", request.url, result.error);
    return result;
}

} // namespace infinity::core::system
