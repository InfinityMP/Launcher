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
#include "core/system/BrowserReturn.h"
#include "core/system/HttpStream.h"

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
                // the head and the body may come apart
                for (std::string &all = asked.emplace_back(); all.empty() || (all.starts_with("POST") && !all.ends_with("}"));) {
                    const auto got = ::recv(s, request, sizeof request, 0);
                    if (got <= 0) break;
                    all.append(request, static_cast<size_t>(got));
                }
                bool there = ::send(s, answers[n].data(), static_cast<int>(answers[n].size()), kSend) > 0;
                for (int i = 0; drips && n + 1 == answers.size() && there && !stop_ && i < 300; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    there = ::send(s, "x", 1, kSend) > 0;
                }
                Close(s);
            }
        });
    }
    void Join() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
    }
    ~Dripping() {
        Join();
        Close(listening_);
    }
    std::string url;
    std::vector<std::string> asked; // each request, once Join was called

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

TEST_CASE("http: a POST carries its body and headers, and never follows a redirect with them") {
    Dripping server({"HTTP/1.1 302 Found\r\nLocation: /there\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", "HTTP/1.1 400 Bad Request\r\nContent-Length: 11\r\nConnection: close\r\n\r\n{\"no\":true}"}, false);
    std::string body;
    system::HttpStreamHandlers handlers;
    handlers.headers = {"apikey: k1", "Content-Type: application/json"};
    handlers.allow_http = true;
    handlers.patience = 5;
    handlers.on_data = [&](const char *data, size_t size) {
        body.append(data, size);
        return true;
    };
    CHECK(system::HttpPostStream(server.url + "token?a=b", "{\"x\":1}", handlers).status == 302);
    body.clear();
    CHECK(system::HttpPostStream(server.url, "{\"x\":2}", handlers).status == 400);
    CHECK(body == "{\"no\":true}");
    server.Join();
    REQUIRE(server.asked.size() == 2);
    CHECK(server.asked[0].starts_with("POST /token?a=b HTTP/1.1"));
    CHECK(server.asked[0].find("apikey: k1\r\n") != std::string::npos);
    CHECK(server.asked[0].ends_with("{\"x\":1}"));
    CHECK(server.asked[1].starts_with("POST / HTTP/1.1")); // not /there
}

TEST_CASE("browser return: each request is answered, a connection that says nothing holds nothing up") {
    using system::BrowserReturn;
    Sockets sockets;
    BrowserReturn back;
    REQUIRE(back.Port() > 0);
    sockaddr_in at{};
    at.sin_family = AF_INET, at.sin_addr.s_addr = htonl(INADDR_LOOPBACK), at.sin_port = htons(static_cast<uint16_t>(back.Port()));
    const Socket silent = ::socket(AF_INET, SOCK_STREAM, 0); // as a browser opens one ahead
    REQUIRE(::connect(silent, reinterpret_cast<sockaddr *>(&at), sizeof at) == 0);
    std::atomic<bool> cancelled = false;
    std::vector<std::string> lines;
    BrowserReturn::End end{};
    std::thread waiting([&] {
        end = back.Wait(
            [&](const std::string &line) {
                lines.push_back(line);
                return BrowserReturn::Page{line.starts_with("GET /callback") ? "in <b>" : "nothing", line.starts_with("GET /callback")};
            },
            cancelled, std::chrono::seconds(20));
    });
    const std::string url = "http://127.0.0.1:" + std::to_string(back.Port());
    CHECK(online::HttpAnswer(url + "/favicon.ico", 5).body.find("nothing") != std::string::npos);
    const auto page = online::HttpAnswer(url + "/callback?state=1", 5);
    waiting.join();
    Close(silent);
    CHECK(page.status == 200);
    CHECK(page.body.find("in &lt;b&gt;") != std::string::npos);
    CHECK(end == BrowserReturn::End::Done);
    CHECK(lines == std::vector<std::string>{"GET /favicon.ico HTTP/1.1", "GET /callback?state=1 HTTP/1.1"});

    const auto nothing = [](const std::string &) { return BrowserReturn::Page{}; };
    CHECK(back.Wait(nothing, cancelled, std::chrono::milliseconds(150)) == BrowserReturn::End::TooLong);
    cancelled = true;
    CHECK(back.Wait(nothing, cancelled, std::chrono::seconds(20)) == BrowserReturn::End::Cancelled);
}
