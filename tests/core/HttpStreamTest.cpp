#include <doctest/doctest.h>

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "core/online/RoomCommunity.h"

using namespace infinity::core;

namespace {

#ifdef _WIN32
using Socket = SOCKET;
void Close(Socket s) { closesocket(s); }
constexpr int kSend = 0;
struct Sockets {
    Sockets() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
    ~Sockets() { WSACleanup(); }
};
#else
using Socket = int;
void Close(Socket s) { ::close(s); }
constexpr int kSend = MSG_NOSIGNAL;
struct Sockets {};
#endif

// Answers on this computer: each request with the next of what it is given, and after the last one a byte every tenth of
// a second for as long as somebody listens.
class Dripping {
  public:
    explicit Dripping(std::vector<std::string> answers, bool drips) {
        listening_ = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET, at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(listening_, reinterpret_cast<sockaddr *>(&at), sizeof at);
        ::listen(listening_, 1);
        socklen_t size = sizeof at;
        ::getsockname(listening_, reinterpret_cast<sockaddr *>(&at), &size);
        url = "http://127.0.0.1:" + std::to_string(ntohs(at.sin_port)) + "/";
        thread_ = std::thread([this, answers = std::move(answers), drips] {
            for (size_t n = 0; n < answers.size(); ++n) {
                const Socket s = ::accept(listening_, nullptr, nullptr);
                char request[2048];
                ::recv(s, request, sizeof request, 0);
                bool there = ::send(s, answers[n].data(), static_cast<int>(answers[n].size()), kSend) > 0;
                for (int i = 0; drips && n + 1 == answers.size() && there && !stop_ && i < 300; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    there = ::send(s, "x", 1, kSend) > 0;
                }
                Close(s);
            }
        });
    }
    ~Dripping() {
        stop_ = true;
        thread_.join();
        Close(listening_);
    }
    std::string url;

  private:
    Sockets sockets_;
    Socket listening_;
    std::atomic<bool> stop_ = false;
    std::thread thread_;
};

} // namespace

TEST_CASE("http: an answer has to be there in time, however slowly it comes") {
    using Clock = std::chrono::steady_clock;
    {
        // through an answer that says where it is by now
        Dripping server({"HTTP/1.1 302 Found\r\nLocation: /there\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello"}, false);
        const online::RoomCommunity::Answer a = online::HttpAnswer(server.url, 5);
        CHECK(a.status == 200);
        CHECK(a.body == "hello");
    }
    // the body, and the head
    for (const std::string first : {"HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n", "HTTP/1.1 200 OK\r\nX-Slow: "}) {
        CAPTURE(first);
        Dripping server({first}, true);
        const auto began = Clock::now();
        const online::RoomCommunity::Answer a = online::HttpAnswer(server.url, 2);
        CHECK(a.status == 0);
        CHECK(Clock::now() - began < std::chrono::seconds(8));
    }
    // nobody there
    std::string gone;
    { gone = Dripping({}, false).url; }
    CHECK(online::HttpAnswer(gone, 2).status == 0);
}