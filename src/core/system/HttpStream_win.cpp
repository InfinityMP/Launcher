#include "core/system/HttpStream.h"

#include <vector>

#define WIN32_LEAN_AND_MEAN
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

std::string LastError(const char *what) { return std::string(what) + " failed (" + std::to_string(GetLastError()) + ")"; }

} // namespace

HttpStreamResult HttpGetStream(const std::string &url, uint64_t offset, const HttpStreamHandlers &handlers) {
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
                               WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        result.error = LastError("WinHttpOpen");
        return result;
    }
    // a minute to connect and for each read: a stalled mirror fails rather than hangs
    const int ms = handlers.patience * 1000;
    WinHttpSetTimeouts(session.h, ms ? ms : 30000, ms ? ms : 30000, ms ? ms : 60000, ms ? ms : 60000);
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(session.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof redirect);
    Handle connect(WinHttpConnect(session.h, std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, 0));
    if (!connect) {
        result.error = LastError("WinHttpConnect");
        return result;
    }
    Handle request(WinHttpOpenRequest(connect.h, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request) {
        result.error = LastError("WinHttpOpenRequest");
        return result;
    }
    std::wstring headers;
    if (offset) headers = L"Range: bytes=" + std::to_wstring(offset) + L"-\r\n";
    for (const std::string &h : handlers.headers) headers += Wide(h) + L"\r\n";
    if (!WinHttpSendRequest(request.h, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headers.empty() ? 0 : static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        result.error = LastError("the request");
        return result;
    }
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status,
                        &size, WINHTTP_NO_HEADER_INDEX);
    result.status = static_cast<int>(status);
    wchar_t length_text[32] = {};
    DWORD length_size = sizeof length_text;
    uint64_t length = 0;
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length_text, &length_size,
                            WINHTTP_NO_HEADER_INDEX))
        length = std::wcstoull(length_text, nullptr, 10);
    if (handlers.on_response && !handlers.on_response(result.status, length)) {
        result.aborted = true;
        return result;
    }

    std::vector<char> buffer(1 << 18);
    for (;;) {
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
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

} // namespace infinity::core::system
