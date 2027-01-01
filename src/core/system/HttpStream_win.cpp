#include "core/system/HttpStream.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

namespace infinity::core::system {

namespace {

std::wstring Wide(const std::string &s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET handle) : h(handle) {}
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    explicit operator bool() const { return h != nullptr; }
};

// A request with a limit for the whole of it (HttpStreamHandlers::patience): WinHTTP's own limits are for each piece, so it
// works on its own threads (WINHTTP_FLAG_ASYNC), and here each step is waited for until the time is up. Without a limit
// each step is done when its call returns.
class Steps {
  public:
    explicit Steps(int patience) : limited_(patience > 0), until_(std::chrono::steady_clock::now() + std::chrono::seconds(patience)) {}
    // Closes the request, and stays until WinHTTP has let go of it.
    ~Steps() {
        if (!request_) return;
        WinHttpCloseHandle(request_);
        if (limited_) WaitForSingleObject(closed_, INFINITE);
    }
    Steps(const Steps &) = delete;
    Steps &operator=(const Steps &) = delete;

    DWORD_PTR Context() const { return limited_ ? reinterpret_cast<DWORD_PTR>(this) : 0; }
    bool Limited() const { return limited_; }
    HINTERNET Request() const { return request_; }
    // Takes the request over. False: there is none.
    bool Take(HINTERNET request) {
        if (!request || !limited_) return (request_ = request) != nullptr;
        DWORD_PTR context = Context();
        constexpr DWORD kinds = WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES;
        if (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context) ||
            WinHttpSetStatusCallback(request, &Steps::OnStatus, kinds, 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
            WinHttpCloseHandle(request);
            return false;
        }
        request_ = request;
        return true;
    }
    // Begins a step and says whether it is done; ends: what WinHTTP calls its end, bytes: what it gave. False:
    // GetLastError() says why.
    template <class F> bool Do(DWORD ends, F begin, DWORD *bytes = nullptr) {
        ends_ = ends; // another step's end, as a redirect may bring one, is not this one's
        if (const BOOL began = begin(); !began || !limited_) return began;
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until_ - std::chrono::steady_clock::now()).count();
        if (WaitForSingleObject(step_, static_cast<DWORD>(std::max<long long>(left, 0))) != WAIT_OBJECT_0) {
            SetLastError(ERROR_WINHTTP_TIMEOUT);
            return false;
        }
        if (error_) SetLastError(error_);
        else if (bytes) *bytes = bytes_;
        return error_ == 0;
    }

  private:
    static void CALLBACK OnStatus(HINTERNET, DWORD_PTR context, DWORD status, void *info, DWORD size) {
        auto *me = reinterpret_cast<Steps *>(context);
        if (!me) return;
        switch (status) {
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(me->closed_); return; // the last word: me may be gone now
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: me->error_ = static_cast<WINHTTP_ASYNC_RESULT *>(info)->dwError; break;
        default:
            if (status != me->ends_) return;
            if (status == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) me->bytes_ = size;
        }
        SetEvent(me->step_);
    }
    struct Event {
        HANDLE h = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ~Event() { CloseHandle(h); }
        operator HANDLE() const { return h; }
    };
    const bool limited_;
    const std::chrono::steady_clock::time_point until_;
    Event step_, closed_;
    std::atomic<DWORD> ends_ = 0;
    DWORD error_ = 0, bytes_ = 0;
    HINTERNET request_ = nullptr;
};

std::string LastError(const char *what) { return std::string(what) + " failed (" + std::to_string(GetLastError()) + ")"; }

// post: the body to send; null: a GET
HttpStreamResult Exchange(const std::string &url, uint64_t offset, const std::string *post, const HttpStreamHandlers &handlers) {
    HttpStreamResult result;
    const std::wstring wurl = Wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    wchar_t host[256], path[4096];
    parts.lpszHostName = host, parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path, parts.dwUrlPathLength = 4096;
    wchar_t extra[4096];
    parts.lpszExtraInfo = extra, parts.dwExtraInfoLength = 4096;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts) || (parts.nScheme != INTERNET_SCHEME_HTTPS && !(handlers.allow_http && parts.nScheme == INTERNET_SCHEME_HTTP))) {
        result.error = "not an https address";
        return result;
    }
    const std::wstring object = std::wstring(path, parts.dwUrlPathLength) + std::wstring(extra, parts.dwExtraInfoLength);

    Handle session(WinHttpOpen(L"InfinityLauncher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, handlers.patience > 0 ? WINHTTP_FLAG_ASYNC : 0));
    if (!session) {
        result.error = LastError("WinHttpOpen");
        return result;
    }
    // a minute to connect and for each read: a stalled mirror fails rather than hangs
    WinHttpSetTimeouts(session.h, 30000, 30000, 60000, 60000);
    DWORD redirect = post ? WINHTTP_OPTION_REDIRECT_POLICY_NEVER : WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(session.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof redirect);
    Handle connect(WinHttpConnect(session.h, std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, 0));
    if (!connect) {
        result.error = LastError("WinHttpConnect");
        return result;
    }
    std::vector<char> buffer(1 << 18);
    Steps steps(handlers.patience); // goes before the buffer, which WinHTTP may still be writing to
    if (!steps.Take(WinHttpOpenRequest(connect.h, post ? L"POST" : L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0))) {
        result.error = LastError("WinHttpOpenRequest");
        return result;
    }
    const HINTERNET request = steps.Request();
    std::wstring headers;
    if (offset) headers = L"Range: bytes=" + std::to_wstring(offset) + L"-\r\n";
    for (const std::string &h : handlers.headers) headers += Wide(h) + L"\r\n";
    const DWORD length_sent = post ? static_cast<DWORD>(post->size()) : 0;
    void *sent = length_sent ? const_cast<char *>(post->data()) : WINHTTP_NO_REQUEST_DATA; // only read
    const auto send = [&] {
        return WinHttpSendRequest(request, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                  headers.empty() ? 0 : static_cast<DWORD>(-1L), sent, length_sent, length_sent, steps.Context());
    };
    if (!steps.Do(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE, send) ||
        !steps.Do(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE, [&] { return WinHttpReceiveResponse(request, nullptr); })) {
        result.error = LastError("the request");
        return result;
    }
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                        &size, WINHTTP_NO_HEADER_INDEX);
    result.status = static_cast<int>(status);
    wchar_t length_text[32] = {};
    DWORD length_size = sizeof length_text;
    uint64_t length = 0;
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length_text, &length_size,
                            WINHTTP_NO_HEADER_INDEX))
        length = std::wcstoull(length_text, nullptr, 10);
    if (handlers.on_response && !handlers.on_response(result.status, length)) {
        result.aborted = true;
        return result;
    }

    for (;;) {
        DWORD read = 0;
        const auto some = [&] { return WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), steps.Limited() ? nullptr : &read); };
        if (!steps.Do(WINHTTP_CALLBACK_STATUS_READ_COMPLETE, some, &read)) {
            result.error = LastError("reading");
            result.status = 0;
            return result;
        }
        if (read == 0) break;
        if (!handlers.on_data(buffer.data(), read)) {
            result.aborted = true;
            return result;
        }
    }
    return result;
}

} // namespace

HttpStreamResult HttpGetStream(const std::string &url, uint64_t offset, const HttpStreamHandlers &handlers) { return Exchange(url, offset, nullptr, handlers); }

HttpStreamResult HttpPostStream(const std::string &url, const std::string &body, const HttpStreamHandlers &handlers) { return Exchange(url, 0, &body, handlers); }

} // namespace infinity::core::system
