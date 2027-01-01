#include "core/system/HttpStream.h"

#include <dlfcn.h>
#include <mutex>
#include <strings.h>

namespace infinity::core::system {

namespace {

// libcurl's stable ABI numbers (curl/curl.h: CURLOPT_* = type base + number), as the npln core uses them, so the
// launcher needs no libcurl to build and starts where it is missing.
enum : int {
    OPT_WRITEDATA = 10001, OPT_URL = 10002, OPT_HTTPHEADER = 10023, OPT_USERAGENT = 10018, OPT_RANGE = 10007, OPT_WRITEFUNCTION = 20011,
    OPT_NOSIGNAL = 99, OPT_TIMEOUT_MS = 155, OPT_CONNECTTIMEOUT_MS = 156, OPT_FOLLOWLOCATION = 52, OPT_MAXREDIRS = 68,
    OPT_REDIR_PROTOCOLS = 182, OPT_PROTOCOLS = 181, OPT_POSTFIELDS = 10015, OPT_POSTFIELDSIZE = 60, OPT_LOW_SPEED_LIMIT = 19, OPT_LOW_SPEED_TIME = 20,
    PROTO_HTTPS = 2,
    INFO_RESPONSE_CODE = 0x200002, INFO_CONTENT_LENGTH_DOWNLOAD_T = 0x600000 + 15,
    GLOBAL_DEFAULT = 3, WRITE_ERROR = 23,
};

struct Curl {
    bool loaded = false;
    void *(*easy_init)() = nullptr;
    int (*easy_setopt)(void *, int, ...) = nullptr;
    int (*easy_perform)(void *) = nullptr;
    int (*easy_getinfo)(void *, int, ...) = nullptr;
    void (*easy_cleanup)(void *) = nullptr;
    const char *(*easy_strerror)(int) = nullptr;
    void *(*slist_append)(void *, const char *) = nullptr;
    void (*slist_free_all)(void *) = nullptr;
    int (*global_init)(long) = nullptr;
};

Curl &Lib() {
    static Curl c;
    static std::once_flag once;
    std::call_once(once, [] {
        static const char *const kNames[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
        void *lib = nullptr;
        for (const char *name : kNames)
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) return;
        auto sym = [lib](auto &field, const char *name) { field = reinterpret_cast<std::remove_reference_t<decltype(field)>>(dlsym(lib, name)); };
        sym(c.easy_init, "curl_easy_init");
        sym(c.easy_setopt, "curl_easy_setopt");
        sym(c.easy_perform, "curl_easy_perform");
        sym(c.easy_getinfo, "curl_easy_getinfo");
        sym(c.easy_cleanup, "curl_easy_cleanup");
        sym(c.easy_strerror, "curl_easy_strerror");
        sym(c.global_init, "curl_global_init");
        sym(c.slist_append, "curl_slist_append");
        sym(c.slist_free_all, "curl_slist_free_all");
        if (!c.easy_init || !c.easy_setopt || !c.easy_perform || !c.easy_getinfo || !c.easy_cleanup || !c.global_init) return;
        c.global_init(GLOBAL_DEFAULT);
        c.loaded = true;
    });
    return c;
}

struct Transfer {
    void *handle;
    const HttpStreamHandlers *handlers;
    HttpStreamResult *result;
    bool started = false;
};

size_t OnBody(char *data, size_t size, size_t n, void *user) {
    auto *t = static_cast<Transfer *>(user);
    const size_t len = size * n;
    Curl &c = Lib();
    if (!t->started) {
        t->started = true;
        long status = 0;
        int64_t length = -1;
        c.easy_getinfo(t->handle, INFO_RESPONSE_CODE, &status);
        c.easy_getinfo(t->handle, INFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
        t->result->status = static_cast<int>(status);
        if (t->handlers->on_response && !t->handlers->on_response(t->result->status, length > 0 ? static_cast<uint64_t>(length) : 0)) {
            t->result->aborted = true;
            return 0;
        }
    }
    if (!t->handlers->on_data(data, len)) {
        t->result->aborted = true;
        return 0;
    }
    return len;
}

// post: the body to send; null: a GET
HttpStreamResult Exchange(const std::string &url, uint64_t offset, const std::string *post, const HttpStreamHandlers &handlers) {
    HttpStreamResult result;
    if (strncasecmp(url.c_str(), "https://", 8) != 0 && !(handlers.allow_http && strncasecmp(url.c_str(), "http://", 7) == 0)) {
        result.error = "not an https address";
        return result;
    }
    Curl &c = Lib();
    if (!c.loaded) {
        result.error = "libcurl not found";
        return result;
    }
    void *h = c.easy_init();
    if (!h) {
        result.error = "curl_easy_init failed";
        return result;
    }
    Transfer transfer{h, &handlers, &result};
    const std::string range = offset ? std::to_string(offset) + "-" : std::string();
    c.easy_setopt(h, OPT_URL, url.c_str());
    c.easy_setopt(h, OPT_USERAGENT, "InfinityLauncher");
    c.easy_setopt(h, OPT_NOSIGNAL, 1L);
    const long protocols = handlers.allow_http ? (PROTO_HTTPS | 1L) : PROTO_HTTPS; // 1: CURLPROTO_HTTP
    c.easy_setopt(h, OPT_PROTOCOLS, protocols);
    c.easy_setopt(h, OPT_FOLLOWLOCATION, post ? 0L : 1L);
    c.easy_setopt(h, OPT_MAXREDIRS, 10L);
    c.easy_setopt(h, OPT_REDIR_PROTOCOLS, protocols);
    c.easy_setopt(h, OPT_CONNECTTIMEOUT_MS, 30000L);
    if (handlers.patience) c.easy_setopt(h, OPT_TIMEOUT_MS, handlers.patience * 1000L); // from the beginning to the end
    c.easy_setopt(h, OPT_LOW_SPEED_LIMIT, 1L); // under a byte a second for a minute: stalled
    c.easy_setopt(h, OPT_LOW_SPEED_TIME, 60L);
    if (offset) c.easy_setopt(h, OPT_RANGE, range.c_str());
    void *header_list = nullptr;
    if (c.slist_append)
        for (const std::string &line : handlers.headers) header_list = c.slist_append(header_list, line.c_str());
    if (header_list) c.easy_setopt(h, OPT_HTTPHEADER, header_list);
    if (post) {
        c.easy_setopt(h, OPT_POSTFIELDS, post->c_str());
        c.easy_setopt(h, OPT_POSTFIELDSIZE, static_cast<long>(post->size()));
    }
    c.easy_setopt(h, OPT_WRITEFUNCTION, &OnBody);
    c.easy_setopt(h, OPT_WRITEDATA, &transfer);
    const int code = c.easy_perform(h);
    if (!transfer.started && code == 0) { // an empty body: the status still counts
        long status = 0;
        c.easy_getinfo(h, INFO_RESPONSE_CODE, &status);
        result.status = static_cast<int>(status);
        if (handlers.on_response) handlers.on_response(result.status, 0);
    }
    if (code != 0 && !(code == WRITE_ERROR && result.aborted)) {
        result.error = c.easy_strerror ? c.easy_strerror(code) : "curl error " + std::to_string(code);
        result.status = 0;
    }
    c.easy_cleanup(h);
    if (header_list && c.slist_free_all) c.slist_free_all(header_list);
    return result;
}

} // namespace

HttpStreamResult HttpGetStream(const std::string &url, uint64_t offset, const HttpStreamHandlers &handlers) { return Exchange(url, offset, nullptr, handlers); }

HttpStreamResult HttpPostStream(const std::string &url, const std::string &body, const HttpStreamHandlers &handlers) { return Exchange(url, 0, &body, handlers); }

} // namespace infinity::core::system
