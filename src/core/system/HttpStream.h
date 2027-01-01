#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace infinity::core::system {

// One GET whose body comes in pieces (a release package of hundreds of MB): WinHTTP on Windows, libcurl (loaded at
// run time) on Linux. Redirects are followed, never from https down to http.
struct HttpStreamResult {
    int status = 0;        // 0: no answer (error says why)
    std::string error;
    bool aborted = false;  // a handler said stop
};

struct HttpStreamHandlers {
    // The answer's status and its body's length (0 unknown); false stops before the body.
    std::function<bool(int status, uint64_t length)> on_response;
    // A piece of the body; false stops.
    std::function<bool(const char *data, size_t size)> on_data;
    // Sent with the request, each "Name: value" (an Authorization); never logged.
    std::vector<std::string> headers;
    // An http:// address is asked too (the player's own file drive, on their network); else https only.
    bool allow_http = false;
    // Seconds for the whole answer (0: no limit, but 30 to be connected and a minute for each piece). For a small one from
    // a server that may be slow on purpose.
    int patience = 0;
};

// offset > 0: asks for the body from that byte on (Range), for a download that resumes; a 206 answer says it was.
HttpStreamResult HttpGetStream(const std::string &url, uint64_t offset, const HttpStreamHandlers &handlers);
// A POST of that body (the headers say what it is). A redirect is the answer and is never followed: what was sent goes to that
// server only.
HttpStreamResult HttpPostStream(const std::string &url, const std::string &body, const HttpStreamHandlers &handlers);

} // namespace infinity::core::system
