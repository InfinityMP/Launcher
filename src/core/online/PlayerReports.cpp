#include "core/online/PlayerReports.h"

#include <utility>

namespace infinity::core::online {

PortalReports::PortalReports(IPortalApi &api) : api_(api) { worker_ = std::thread([this] { Work(); }); }

PortalReports::~PortalReports() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

uint64_t PortalReports::File(const std::string &name, ReportReason reason) {
    std::lock_guard lock(mutex_);
    queue_.push_back({++last_ticket_, name, reason});
    wake_.notify_all();
    return last_ticket_;
}

std::optional<ReportOutcome> PortalReports::Take(uint64_t ticket) {
    std::lock_guard lock(mutex_);
    const auto it = done_.find(ticket);
    if (it == done_.end()) return std::nullopt;
    ReportOutcome outcome = std::move(it->second);
    done_.erase(it);
    return outcome;
}

void PortalReports::Work() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        const PortalResult<bool> r = api_.ReportPlayer(job.name, job.reason);
        std::lock_guard lock(mutex_);
        done_[job.ticket] = {r.value.value_or(false), r.status, r.error};
    }
}

} // namespace infinity::core::online
