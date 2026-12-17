#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/online/PortalApi.h"

namespace infinity::core::online {

// How a report ended.
struct ReportOutcome {
    bool filed = false;
    int status = 0;     // the portal's answer (0: none)
    std::string error;  // the portal's words
};

// Reports on players, sent off the window's thread. Every call returns at once.
class IPlayerReports {
  public:
    virtual ~IPlayerReports() = default;
    // Sends a report; its ticket.
    virtual uint64_t File(const std::string &name, ReportReason reason) = 0;
    // A ticket's outcome once the portal answered, given once; nullopt while it is on its way.
    virtual std::optional<ReportOutcome> Take(uint64_t ticket) = 0;
};

// The reports through the portal's launcher API, one at a time on a worker of their own.
class PortalReports final : public IPlayerReports {
  public:
    explicit PortalReports(IPortalApi &api);
    ~PortalReports() override; // waits for the report on its way
    PortalReports(const PortalReports &) = delete;
    PortalReports &operator=(const PortalReports &) = delete;

    uint64_t File(const std::string &name, ReportReason reason) override;
    std::optional<ReportOutcome> Take(uint64_t ticket) override;

  private:
    struct Job {
        uint64_t ticket = 0;
        std::string name;
        ReportReason reason = ReportReason::Other;
    };
    void Work();

    IPortalApi &api_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> queue_;
    std::map<uint64_t, ReportOutcome> done_;
    uint64_t last_ticket_ = 0;
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
