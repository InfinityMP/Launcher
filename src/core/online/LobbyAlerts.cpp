#include "core/online/LobbyAlerts.h"

#include <algorithm>
#include <charconv>
#include <ctime>
#include <utility>

#include "core/log/Log.h"

namespace infinity::core::online {

using std::chrono::milliseconds;

bool InQuietHours(std::string_view hours, int hour) {
    int from = -1, until = -1;
    const char *end = hours.data() + hours.size();
    const auto first = std::from_chars(hours.data(), end, from);
    if (first.ec != std::errc() || first.ptr == end || *first.ptr != '-') return false;
    const auto second = std::from_chars(first.ptr + 1, end, until);
    if (second.ec != std::errc() || second.ptr != end || from < 0 || from > 23 || until < 0 || until > 23) return false;
    return from <= until ? hour >= from && hour < until : hour >= from || hour < until;
}

bool QuietNow(const AlertSettings &settings) {
    const std::time_t now = std::time(nullptr);
    std::tm here{};
#ifdef _WIN32
    localtime_s(&here, &now);
#else
    localtime_r(&now, &here);
#endif
    return InQuietHours(settings.Quiet(), here.tm_hour);
}

LobbyAlerts::LobbyAlerts(Source source, milliseconds least) : source_(std::move(source)), least_(least), worker_([this] { Work(); }) {}

LobbyAlerts::~LobbyAlerts() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void LobbyAlerts::CanTell(bool now) {
    {
        const std::lock_guard lock(mutex_);
        if (can_tell_ == now) return;
        can_tell_ = now;
    }
    wake_.notify_all();
}

std::vector<LobbyAlert> LobbyAlerts::Take() {
    const std::lock_guard lock(mutex_);
    return std::exchange(come_, {});
}

std::vector<std::string> LobbyAlerts::Follows() {
    const std::lock_guard lock(mutex_);
    return follows_;
}

void LobbyAlerts::Work() {
    std::optional<int64_t> after; // none: the first answer only says where the list is, what opened before is not news
    int failed = 0;
    bool none = false;
    std::unique_lock lock(mutex_);
    for (;;) {
        // a player who cannot be told has their place kept, not lost: the first answer is asked for all the same
        wake_.wait(lock, [&] { return stop_ || can_tell_ || !after; });
        if (stop_) return;
        lock.unlock();
        PortalResult<AlertList> answer = source_(after);
        lock.lock();
        if (stop_) return;
        milliseconds pause = least_;
        if (answer.value) {
            failed = 0;
            pause = std::max(least_, milliseconds(std::clamp(answer.value->every, 0, 3600) * 1000));
            follows_ = std::move(answer.value->follows);
            if (!after) after = answer.value->seq;
            else if (can_tell_) { // else they began a game meanwhile: asked again from the same place
                std::move(answer.value->alerts.begin(), answer.value->alerts.end(), std::back_inserter(come_));
                after = std::max(*after, answer.value->seq);
            }
        } else if (answer.status == 404) {
            if (std::exchange(none, true) == false) log::Info("alerts: this site has none");
            pause = least_ * 120;
        } else if (answer.error == kNotSignedIn) {
            pause = least_ * 4;
        } else { // away, or asked too often: a longer and longer pause
            if (++failed == 1) log::Info("alerts: no answer ({} {})", answer.status, answer.error);
            pause = least_ * (int64_t{4} << std::min(failed - 1, 4));
        }
        wake_.wait_for(lock, pause, [this] { return stop_; });
    }
}

} // namespace infinity::core::online
