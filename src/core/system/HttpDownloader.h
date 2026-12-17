#pragma once

#include "core/system/Download.h"

namespace infinity::core::system {

// IDownloader over HttpGetStream (WinHTTP / libcurl).
class HttpDownloader final : public IDownloader {
  public:
    DownloadResult Download(const DownloadRequest &request, const ProgressHandler &on_progress, const std::atomic<bool> &cancel) override;
};

} // namespace infinity::core::system
