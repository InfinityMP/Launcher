#include "core/system/BrowserReturn.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <vector>

namespace infinity::core::system {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr int kSend = 0;
void CloseSocket(Socket s) { closesocket(s); }
int Poll(std::vector<pollfd> &all, int ms) { return WSAPoll(all.data(), static_cast<ULONG>(all.size()), ms); }
void EndSending(Socket s) { ::shutdown(s, SD_SEND); }
// never waited on, and no game started meanwhile has it
void Prepare(Socket s) {
    u_long on = 1;
    ioctlsocket(s, static_cast<long>(FIONBIO), &on);
    SetHandleInformation(reinterpret_cast<HANDLE>(s), HANDLE_FLAG_INHERIT, 0);
}
bool NothingYet() { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
using Socket = int;
constexpr int kSend = MSG_NOSIGNAL;
void CloseSocket(Socket s) { ::close(s); }
int Poll(std::vector<pollfd> &all, int ms) { return ::poll(all.data(), static_cast<nfds_t>(all.size()), ms); }
void EndSending(Socket s) { ::shutdown(s, SHUT_WR); }
void Prepare(Socket s) {
    ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    ::fcntl(s, F_SETFD, FD_CLOEXEC);
}
bool NothingYet() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
#endif

constexpr size_t kConnections = 32, kRequest = 64 * 1024;

std::string Escaped(const std::string &text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

void Send(Socket s, const std::string &text) {
    const std::string body = "<!doctype html><meta charset=utf-8><title>Infinity Launcher</title><body style=\"background:#10131a;color:#eef1f6;"
                             "font:18px system-ui;display:grid;place-items:center;height:90vh;margin:0 24px;text-align:center\"><p dir=auto>" + Escaped(text) + "</p>";
    const std::string all = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n"
                            "Connection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    // small enough for the system to take whole; a tab closed already is no failure
    (void)::send(s, all.data(), static_cast<int>(all.size()), kSend);
    EndSending(s);
}

struct Connection {
    Socket socket;
    std::string said;
};

// What came on it. True once the request is whole (its blank line), or the connection ended.
bool Read(Connection &c, bool *ended) {
    char buffer[4096];
    for (;;) {
        const auto n = ::recv(c.socket, buffer, static_cast<int>(sizeof buffer), 0);
        if (n < 0 && NothingYet()) return false;
        if (n <= 0) return *ended = true;
        c.said.append(buffer, static_cast<size_t>(n));
        if (c.said.find("\r\n\r\n") != std::string::npos || c.said.find("\n\n") != std::string::npos) return true;
        if (c.said.size() > kRequest) return *ended = true;
    }
}

} // namespace

BrowserReturn::BrowserReturn() {
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    const Socket s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (static_cast<intptr_t>(s) == -1) return;
    Prepare(s);
#ifdef _WIN32
    const BOOL alone = TRUE; // no other program can take the same port
    ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&alone), sizeof alone);
#endif
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof at;
    if (::bind(s, reinterpret_cast<sockaddr *>(&at), sizeof at) != 0 || ::listen(s, 16) != 0 ||
        ::getsockname(s, reinterpret_cast<sockaddr *>(&at), &size) != 0) {
        CloseSocket(s);
        return;
    }
    listening_ = static_cast<intptr_t>(s);
    port_ = ntohs(at.sin_port);
}

BrowserReturn::~BrowserReturn() {
    if (listening_ != -1) CloseSocket(static_cast<Socket>(listening_));
#ifdef _WIN32
    WSACleanup();
#endif
}

BrowserReturn::End BrowserReturn::Wait(const std::function<Page(const std::string &)> &answer, const std::atomic<bool> &cancelled,
                                       std::chrono::milliseconds patience) {
    using Clock = std::chrono::steady_clock;
    const auto until = Clock::now() + patience;
    const Socket listening = static_cast<Socket>(listening_);
    std::vector<Connection> open;
    End end = End::TooLong;
    while (listening_ != -1) {
        if (cancelled) {
            end = End::Cancelled;
            break;
        }
        if (Clock::now() >= until) break;
        std::vector<pollfd> all(1 + open.size());
        all[0].fd = listening, all[0].events = POLLIN;
        for (size_t i = 0; i < open.size(); ++i) all[i + 1].fd = open[i].socket, all[i + 1].events = POLLIN;
        if (Poll(all, 100) <= 0) continue;
        bool done = false;
        for (size_t i = open.size(); i-- > 0 && !done;) {
            if (!all[i + 1].revents) continue;
            bool ended = false;
            if (!Read(open[i], &ended)) continue;
            if (!ended) {
                const Page page = answer(open[i].said.substr(0, open[i].said.find_first_of("\r\n")));
                Send(open[i].socket, page.text);
                done = page.done;
            }
            CloseSocket(open[i].socket);
            open.erase(open.begin() + static_cast<std::ptrdiff_t>(i));
        }
        if (done) {
            end = End::Done;
            break;
        }
        if (!all[0].revents) continue;
        const Socket from = ::accept(listening, nullptr, nullptr);
        if (static_cast<intptr_t>(from) == -1) continue;
        Prepare(from);
        if (open.size() == kConnections) CloseSocket(open.front().socket), open.erase(open.begin()); // the one that said nothing the longest
        open.push_back({from, {}});
    }
    for (const Connection &c : open) CloseSocket(c.socket);
    return end;
}

} // namespace infinity::core::system
