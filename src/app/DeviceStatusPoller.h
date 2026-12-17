#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>

#include "ui/nav/DeviceStatus.h"

namespace infinity::app {

// Reads the battery and the network every few seconds on a thread of its own (a read may wait on the system), so
// the window's frames never do.
class DeviceStatusPoller final : public ui::IDeviceStatus {
  public:
    DeviceStatusPoller();
    ~DeviceStatusPoller() override;
    DeviceStatusPoller(const DeviceStatusPoller &) = delete;
    DeviceStatusPoller &operator=(const DeviceStatusPoller &) = delete;

    ui::DeviceSnapshot Snapshot() const override;

  private:
    void Work();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    ui::DeviceSnapshot snapshot_;
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::app
