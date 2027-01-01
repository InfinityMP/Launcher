#include "core/games/WebAccount.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <ctime>
#include <utility>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/system/BrowserReturn.h"
#include "core/system/HttpStream.h"

extern "C" {
#include "plat.h"
}

namespace infinity::core::games {

namespace log = core::log;
using Phase = GameAccountSnapshot::Phase;

namespace {

std::string RandomHex(size_t bytes) {
    std::string raw(bytes, '\0'), out;
    if (!plat_random(raw.data(), raw.size())) return {};
    for (const char c : raw) {
        constexpr std::string_view digits = "0123456789abcdef";
        const auto b = static_cast<uint8_t>(c);
        out += digits[b >> 4], out += digits[b & 15];
    }
    return out;
}

std::string Unescaped(std::string_view text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned value = 0;
        if (text[i] == '%' && i + 2 < text.size() && std::from_chars(text.data() + i + 1, text.data() + i + 3, value, 16).ptr == text.data() + i + 3)
            out += static_cast<char>(value), i += 2;
        else out += text[i] == '+' ? ' ' : text[i];
    }
    return out;
}

// A token as one goes into a request: nothing that would end a header or a JSON text.
bool Token(const std::string &text) {
    return !text.empty() && text.size() < 8192 && std::all_of(text.begin(), text.end(), [](char c) { return c > 0x20 && c < 0x7f && c != '"' && c != '\\'; });
}

// text with {name} for value, wherever it is.
std::string With(std::string text, const std::string &name, const std::string &value) {
    for (size_t at; (at = text.find(name)) != std::string::npos;) text.replace(at, name.size(), value);
    return text;
}

int64_t Seconds(const std::map<std::string, std::string> &parts, const char *name) {
    int64_t at = 0;
    if (const auto it = parts.find(name); it != parts.end()) std::from_chars(it->second.data(), it->second.data() + it->second.size(), at);
    return at;
}

} // namespace

WebAnswer PostWeb(const std::string &url, const std::map<std::string, std::string> &headers, const std::string &bearer, const std::string &json) {
    WebAnswer answer;
    system::HttpStreamHandlers handlers;
    handlers.headers = {"Content-Type: application/json", "Accept: application/json"};
    for (const auto &[name, value] : headers) handlers.headers.push_back(name + ": " + value);
    if (!bearer.empty()) handlers.headers.push_back("Authorization: Bearer " + bearer);
    handlers.patience = 15;
    handlers.on_data = [&](const char *data, size_t size) {
        answer.body.append(data, size);
        return answer.body.size() <= 256 * 1024;
    };
    const system::HttpStreamResult r = system::HttpPostStream(url, json, handlers);
    answer.status = r.aborted ? 0 : r.status;
    if (!answer.status) log::Info("account: no answer ({})", r.error);
    return answer;
}

std::optional<std::map<std::string, std::string>> TicketParts(const std::string &format, const std::string &ticket) {
    if (ticket.empty() || ticket.size() > 4096 || ticket.front() == ' ' || ticket.back() == ' ') return std::nullopt;
    if (!std::all_of(ticket.begin(), ticket.end(), [](char c) { return c >= 0x20 && c <= 0x7e; })) return std::nullopt;
    std::map<std::string, std::string> parts;
    size_t at = 0;
    for (size_t f = 0; f < format.size() && at <= ticket.size();) {
        const size_t close = format[f] == '{' ? format.find('}', f) : std::string::npos;
        if (close == std::string::npos) { // a sign of the format's own
            if (at == ticket.size()) break;
            if (ticket[at] != format[f]) return std::nullopt;
            ++at, ++f;
            continue;
        }
        const size_t end = close + 1 < format.size() ? std::min(ticket.find(format[close + 1], at), ticket.size()) : ticket.size();
        parts[format.substr(f + 1, close - f - 1)] = ticket.substr(at, end - at);
        at = end, f = close + 1;
    }
    for (const char *needed : {"name", "expires"}) // those that it has to have, when the format does
        if (format.find("{" + std::string(needed) + "}") != std::string::npos && parts[needed].empty()) return std::nullopt;
    if (parts.contains("expires") && Seconds(parts, "expires") <= 0) return std::nullopt;
    return parts;
}

std::chrono::milliseconds TicketRenewal(const std::map<std::string, std::string> &parts) {
    const int64_t until = Seconds(parts, "expires"), issued = Seconds(parts, "issued");
    if (until <= 0) return std::chrono::minutes(5);
    const int64_t from = issued > 0 ? issued : static_cast<int64_t>(std::time(nullptr)); // its own, whatever this computer's clock says
    return std::chrono::seconds(std::clamp<int64_t>((until - from) / 2, 2 * 60, 30 * 60));
}

WebReturn WebReturnFrom(const std::string &line, const std::string &state) {
    WebReturn out;
    if (!line.starts_with("GET ")) return out;
    const std::string target = line.substr(4, line.find(' ', 4) - 4);
    const size_t q = target.find('?');
    if (q == std::string::npos || target.substr(0, q) != "/callback") return out;
    std::map<std::string, std::string> args;
    for (size_t at = q + 1; at < target.size();) {
        const size_t end = std::min(target.find('&', at), target.size()), is = target.find('=', at);
        if (is < end) args[Unescaped(std::string_view(target).substr(at, is - at))] = Unescaped(std::string_view(target).substr(is + 1, end - is - 1));
        at = end + 1;
    }
    if (state.empty() || args["state"] != state) return out;
    for (const char *key : {"error_description", "error"})
        if (out.error.empty()) out.error = args[key].substr(0, 200);
    std::erase_if(out.error, [](char c) { return static_cast<uint8_t>(c) < 0x20 || c == 0x7f; });
    if (out.error.empty() && Token(args["refresh_token"])) out.refresh_token = args["refresh_token"];
    return out;
}

bool SessionEnded(const WebAnswer &answer) {
    if (answer.status != 400 && answer.status != 401) return false;
    const json::Doc doc(answer.body);
    const std::string code = json::Str(doc.Root(), "error_code");
    constexpr std::array<std::string_view, 6> over = {"refresh_token_not_found", "refresh_token_already_used", "session_not_found", "session_expired", "user_not_found", "user_banned"};
    return json::Str(doc.Root(), "error") == "invalid_grant" || std::find(over.begin(), over.end(), code) != over.end() ||
           (!code.empty() && json::Str(doc.Root(), "msg").starts_with("Invalid Refresh Token"));
}

WebAccount::WebAccount(std::string service, WebSignIn how, std::shared_ptr<shares::ISecretStore> secrets, std::string key, WebPost post, std::chrono::milliseconds patience)
    : service_(std::move(service)), how_(std::move(how)), secrets_(std::move(secrets)), key_(std::move(key)), post_(std::move(post)), patience_(patience) {
    if (const auto kept = Kept()) session_ = *kept, seen_ = kept->refresh, shown_.phase = Phase::SignedIn, shown_.name = kept->name;
}

WebAccount::~WebAccount() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
        if (cancelled_) *cancelled_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

GameAccountSnapshot WebAccount::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return shown_;
}

std::string WebAccount::AccountPage() const { return how_.account_page; }

void WebAccount::Work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return closing_ || !jobs_.empty(); });
        if (closing_) return;
        const auto job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        job();
        lock.lock();
    }
}

// with mutex_ held
void WebAccount::Do(std::function<void()> job) {
    jobs_.push_back(std::move(job));
    if (!worker_.joinable()) worker_ = std::thread([this] { Work(); });
    wake_.notify_all();
}

// ---- the session in the store: the refresh token, and the name it had

std::optional<WebAccount::Session> WebAccount::Kept() const {
    const auto kept = secrets_->Get(key_);
    if (!kept) return std::nullopt;
    const size_t nl = kept->find('\n');
    Session session;
    session.refresh = kept->substr(0, nl);
    if (nl != std::string::npos) session.name = kept->substr(nl + 1);
    if (!Token(session.refresh)) return std::nullopt;
    return session;
}

void WebAccount::Keep(const Session &session) {
    if (secrets_->Put(key_, session.refresh + "\n" + session.name)) seen_ = session.refresh;
    else log::Warning("account: the sign-in cannot be kept: it lasts until the launcher closes");
}

std::optional<WebAccount::Session> WebAccount::Newer() const {
    auto kept = Kept();
    return kept && kept->refresh != session_.refresh && kept->refresh != seen_ ? kept : std::nullopt;
}

void WebAccount::Forget(std::string error) {
    ++generation_;
    session_ = {}, seen_.clear();
    shown_ = {};
    shown_.error = std::move(error);
    secrets_->Erase(key_);
}

// ---- signing in and out

std::string WebAccount::SignIn(SignInPages pages) {
    const std::lock_guard lock(mutex_);
    if (shown_.phase == Phase::InBrowser) return shown_.page; // the same one again
    if (shown_.phase != Phase::SignedOut) return {};
    auto back = std::make_shared<system::BrowserReturn>();
    const std::string state = RandomHex(24);
    if (!back->Port() || state.empty()) {
        shown_.error = "no-port";
        return {};
    }
    const uint64_t mine = ++generation_;
    cancelled_ = std::make_shared<std::atomic<bool>>(false);
    shown_ = {};
    shown_.phase = Phase::InBrowser;
    shown_.page = With(With(how_.page, "{port}", std::to_string(back->Port())), "{state}", state);
    Do([this, back, state, mine, cancelled = cancelled_, pages = std::move(pages)] {
        WebReturn came;
        const auto end = back->Wait(
            [&](const std::string &line) {
                came = WebReturnFrom(line, state);
                if (!came.error.empty()) return system::BrowserReturn::Page{pages.failed + " " + came.error, true};
                if (came.refresh_token.empty()) return system::BrowserReturn::Page{pages.nothing, false};
                return system::BrowserReturn::Page{pages.done, true};
            },
            *cancelled, patience_);
        using End = system::BrowserReturn::End;
        if (end == End::Cancelled) return;
        if (end == End::TooLong) Fail(mine, "too-long");
        else if (!came.error.empty()) Fail(mine, "refused", came.error);
        else FinishSignIn(came.refresh_token, mine);
    });
    return shown_.page;
}

void WebAccount::Fail(uint64_t mine, std::string error, std::string detail) {
    const std::lock_guard lock(mutex_);
    if (generation_ != mine) return;
    log::Info("account: the sign-in did not go through ({})", error);
    shown_ = {};
    shown_.error = std::move(error), shown_.detail = std::move(detail);
}

void WebAccount::FinishSignIn(const std::string &refresh, uint64_t mine) {
    {
        const std::lock_guard lock(mutex_);
        if (generation_ != mine) return;
        shown_.phase = Phase::Finishing, shown_.page.clear();
    }
    const std::lock_guard asking(asking_);
    if (const Got got = Renew(refresh, mine); got != Got::Yes) {
        Fail(mine, got == Got::Ended ? "ended" : "no-answer");
        return;
    }
    // its ticket says who the player is, and that the account can play
    const bool plays = !TicketFor(mine).text.empty();
    const std::lock_guard lock(mutex_);
    if (generation_ != mine) return;
    if (!plays) shown_.error = "no-ticket";
    log::Info("account: signed in{}", plays ? "" : ", but no ticket came for it");
}

void WebAccount::CancelSignIn() {
    const std::lock_guard lock(mutex_);
    if (shown_.phase != Phase::InBrowser) return;
    *cancelled_ = true;
    ++generation_;
    shown_ = {};
}

void WebAccount::SignOut() {
    const std::lock_guard lock(mutex_);
    if (cancelled_) *cancelled_ = true;
    Session was = session_;
    Forget({});
    log::Info("account: signed out");
    if (was.refresh.empty() || how_.sign_out.empty()) return;
    // here first; then the service is told
    Do([this, was = std::move(was)]() mutable {
        const std::lock_guard asking(asking_);
        if (was.access.empty() || std::chrono::steady_clock::now() >= was.access_until) {
            const WebAnswer answer = Ask(how_.refresh, {}, "{\"refresh_token\":\"" + was.refresh + "\"}");
            const json::Doc doc(answer.body);
            was.access = answer.status == 200 ? json::Str(doc.Root(), "access_token") : std::string();
        }
        if (Token(was.access)) Ask(how_.sign_out, was.access, "{}");
    });
}

// ---- the service

WebAccount::Got WebAccount::Renew(std::string refresh, uint64_t mine) {
    for (int attempt = 0;; ++attempt) {
        const WebAnswer answer = Ask(how_.refresh, {}, "{\"refresh_token\":\"" + refresh + "\"}");
        if (SessionEnded(answer)) {
            // another launcher of this player may have used it in this moment: its new one is in the store then
            const std::lock_guard lock(mutex_);
            if (const auto newer = attempt == 0 ? Newer() : std::nullopt) {
                refresh = seen_ = newer->refresh;
                continue;
            }
            return Got::Ended;
        }
        const json::Doc doc(answer.body);
        Session session;
        session.access = json::Str(doc.Root(), "access_token"), session.refresh = json::Str(doc.Root(), "refresh_token");
        if (answer.status != 200 || !Token(session.access) || !Token(session.refresh)) {
            log::Info("account: the session was not renewed ({} {})", answer.status, json::Str(doc.Root(), "error_code"));
            return Got::NoAnswer;
        }
        const auto seconds = static_cast<int64_t>(std::clamp(json::Num(doc.Root(), "expires_in", 3600), 0.0, 30.0 * 86400));
        session.access_until = std::chrono::steady_clock::now() + std::chrono::seconds(std::max<int64_t>(seconds - 60, 0));
        const std::lock_guard lock(mutex_);
        if (generation_ != mine) return Got::NoAnswer; // signed out while it was on its way
        session.name = session_.name;
        session_ = session;
        shown_.phase = Phase::SignedIn, shown_.error.clear(), shown_.detail.clear();
        Keep(session_); // at once: the token before it is used up
        return Got::Yes;
    }
}

WebAccount::Ticket WebAccount::TicketFor(uint64_t mine) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        Session now;
        {
            const std::lock_guard lock(mutex_);
            if (generation_ != mine) return {{}, {}, true};
            if (const auto newer = Newer()) session_ = *newer, seen_ = newer->refresh, shown_.name = newer->name;
            now = session_;
        }
        if (now.refresh.empty()) return {{}, {}, true};
        if (now.access.empty() || std::chrono::steady_clock::now() >= now.access_until) {
            const Got got = Renew(now.refresh, mine);
            if (got == Got::Ended) {
                const std::lock_guard lock(mutex_);
                if (generation_ == mine) log::Info("account: the service ended the session"), Forget("ended");
                return {{}, {}, true};
            }
            if (got == Got::NoAnswer) return {};
            const std::lock_guard lock(mutex_);
            now = session_;
        }
        const WebAnswer answer = Ask(how_.ticket, now.access, "{}");
        const std::lock_guard lock(mutex_);
        if (generation_ != mine) return {{}, {}, true}; // signed out while it was on its way
        if (answer.status == 401 && attempt == 0) { // the access token ended early: a new one, once
            session_.access.clear();
            continue;
        }
        const json::Doc doc(answer.body);
        const std::string ticket = how_.ticket_key.empty() ? json::Str(doc.Root()) : json::Str(doc.Root(), how_.ticket_key.c_str());
        const auto parts = TicketParts(how_.ticket_format, ticket);
        if (answer.status != 200 || !parts) {
            log::Info("account: no ticket ({} {})", answer.status, json::Str(doc.Root(), "code"));
            return {};
        }
        shown_.error.clear();
        if (const auto name = parts->find("name"); name != parts->end() && name->second != session_.name) {
            session_.name = shown_.name = name->second;
            Keep(session_);
        }
        return {ticket, TicketRenewal(*parts), false};
    }
    return {};
}

WebAccount::Ticket WebAccount::NewTicket() {
    const std::lock_guard asking(asking_);
    uint64_t mine;
    {
        const std::lock_guard lock(mutex_);
        mine = generation_;
        if (shown_.phase != Phase::SignedIn) return {{}, {}, true};
    }
    return TicketFor(mine);
}

} // namespace infinity::core::games
