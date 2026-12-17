#include "app/DeviceStatusPoller.h"

#include <chrono>

namespace infinity::app {

namespace {
constexpr auto kEvery = std::chrono::seconds(5);
} // namespace

DeviceStatusPoller::DeviceStatusPoller() : worker_([this] { Work(); }) {}

DeviceStatusPoller::~DeviceStatusPoller() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

ui::DeviceSnapshot DeviceStatusPoller::Snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

void DeviceStatusPoller::Work() {
    for (;;) {
        ui::DeviceSnapshot read;
        read.battery = core::system::ReadBattery();
        read.network = core::system::ReadNetwork();
        std::unique_lock lock(mutex_);
        snapshot_ = read;
        if (wake_.wait_for(lock, kEvery, [this] { return stop_; })) return;
    }
}

} // namespace infinity::app
