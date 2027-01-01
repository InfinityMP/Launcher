#include "core/games/TicketKeeper.h"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <utility>

#include "core/log/Log.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

bool WriteTicket(const fs::path &file, const std::string &ticket) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path fresh = file;
    fresh += ".tmp";
    bool written = false;
    {
        std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
#ifndef _WIN32
        fs::permissions(fresh, fs::perms::owner_read | fs::perms::owner_write, ec); // the player's alone, before anything is in it
#endif
        out << ticket;
        out.close();
        written = out.good();
    }
    if (written) {
        fs::rename(fresh, file, ec);
        written = !ec;
    }
    if (!written) fs::remove(fresh, ec);
    return written;
}

void TicketKeeper::Keep(const Source &source, std::chrono::milliseconds first, const fs::path &file, const Running &running) {
    using Clock = std::chrono::steady_clock;
    std::unique_lock lock(mutex_);
    const uint64_t mine = generation_;
    auto due = Clock::now() + first; // the next ticket
    for (;;) {
        // closing (no window left): the game is looked at every few seconds, so the launcher ends soon after it
        const auto look = closing_ ? std::min<Clock::time_point>(due, Clock::now() + look_) : due;
        const bool was_closing = closing_;
        wake_.wait_until(lock, look, [&] { return generation_ != mine || closing_ != was_closing; });
        if (generation_ != mine) return;
        lock.unlock();
        if (!running()) {
            log::Info("tickets: the game ended: its ticket is no longer renewed");
            return;
        }
        if (Clock::now() >= due) {
            const auto ticket = source();
            const bool written = ticket && WriteTicket(file, ticket->text);
            if (!written) log::Info("tickets: the game's was not renewed: again in {} s", retry_.count() / 1000);
            due = Clock::now() + (written ? ticket->next : retry_);
        }
        lock.lock();
    }
}

void TicketKeeper::Start(Source source, std::chrono::milliseconds first, fs::path file, Running running) {
    {
        const std::lock_guard lock(mutex_);
        ++generation_;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this, source = std::move(source), first, file = std::move(file), running = std::move(running)] { Keep(source, first, file, running); });
}

void TicketKeeper::Close() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) {
        log::Info("tickets: the launcher closes: the game's ticket is renewed until the game ends");
        thread_.join();
    }
}

TicketKeeper::~TicketKeeper() { Close(); }

} // namespace infinity::core::games
