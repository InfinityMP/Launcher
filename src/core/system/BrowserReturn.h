#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

namespace infinity::core::system {

// Where a sign-in page in the player's browser comes back to (RFC 8252's loopback redirect): a port of this computer alone
// (127.0.0.1, whichever is free), which answers each request with a short page.
class BrowserReturn {
  public:
    BrowserReturn();
    ~BrowserReturn();
    BrowserReturn(const BrowserReturn &) = delete;
    BrowserReturn &operator=(const BrowserReturn &) = delete;

    int Port() const { return port_; } // 0: none could be had

    // What a request is answered with, and whether it was the one waited for.
    struct Page {
        std::string text;
        bool done = false;
    };
    enum class End { Done, Cancelled, TooLong };
    // Blocking: gives every request's first line ("GET /callback?... HTTP/1.1") to answer until one is the one waited for. A browser
    // opens connections ahead that say nothing: they are read side by side, and hold nothing up.
    End Wait(const std::function<Page(const std::string &request_line)> &answer, const std::atomic<bool> &cancelled, std::chrono::milliseconds patience);

  private:
    intptr_t listening_ = -1;
    int port_ = 0;
};

} // namespace infinity::core::system
