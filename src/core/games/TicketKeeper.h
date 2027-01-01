#pragma once

// A game's ticket for a server, in the file the game reads it from, new before it ends while the game runs.

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace infinity::core::games {

// Written whole, for this user alone (a new file put in place of the old one, so a read never sees half).
bool WriteTicket(const std::filesystem::path &file, const std::string &ticket);

class TicketKeeper {
  public:
    // A ticket, and how long until the next one.
    struct Ticket {
        std::string text;
        std::chrono::milliseconds next;
    };
    using Source = std::function<std::optional<Ticket>()>; // blocking; nullopt: none came
    using Running = std::function<bool()>;                 // the game runs

    explicit TicketKeeper(std::chrono::milliseconds retry = std::chrono::seconds(30), std::chrono::milliseconds look = std::chrono::seconds(5)) : retry_(retry), look_(look) {}
    // While a game it keeps a ticket for still runs, waits for it to end (the launcher's process ends then).
    ~TicketKeeper();
    TicketKeeper(const TicketKeeper &) = delete;
    TicketKeeper &operator=(const TicketKeeper &) = delete;

    // On a thread of its own, in place of the one before: source's tickets go to file, the next one after first, while the game runs
    // (again after retry when none came).
    void Start(Source source, std::chrono::milliseconds first, std::filesystem::path file, Running running);
    // The same, blocking.
    void Keep(const Source &source, std::chrono::milliseconds first, const std::filesystem::path &file, const Running &running);
    // The launcher closes: returns once the game has ended. It is looked at every look from now on, so that is soon after.
    void Close();

  private:
    std::chrono::milliseconds retry_, look_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool closing_ = false;
    uint64_t generation_ = 0; // a new start's replaces the one before
    std::thread thread_;
};

} // namespace infinity::core::games
