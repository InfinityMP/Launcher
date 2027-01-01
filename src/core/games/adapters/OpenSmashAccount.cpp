#include "core/games/adapters/OpenSmashAccount.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <map>
#include <utility>

#include "core/games/JsonRead.h"
#include "core/games/adapters/OpenSmash.h"
#include "core/log/Log.h"
#include "core/system/BrowserReturn.h"
#include "core/system/HttpStream.h"

extern "C" {
#include "plat.h"
}

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;
using Phase = GameAccountSnapshot::Phase;

namespace {

// OpenSmash.Core/account_service.json
constexpr const char *kService = "https://gnufjvqwynxmudpgrded.supabase.co";
constexpr const char *kKey = "sb_publishable_v5DkzLiVBpTnDMy6BdpI7A_rqZSSQWz";
constexpr const char *kSignInPage = "https://account.opensmashultimate.com/launcher";
constexpr const char *kAccountPage = "https://account.opensmashultimate.com/account";

constexpr const char *kKept = "opensmash"; // the session's key in the store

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

std::string NameOf(const std::string &ticket) {
    const size_t a = ticket.find('|');
    return ticket.substr(a + 1, ticket.find('|', a + 1) - a - 1);
}

} // namespace

SmashNetwork SmashNetworkOf(const fs::path &install) {
    std::ifstream in(install / "config" / "online_network.txt", std::ios::binary);
    std::string word;
    in >> word;
    std::transform(word.begin(), word.end(), word.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return word == "opensmash" ? SmashNetwork::OpenSmash : word == "offline" ? SmashNetwork::Offline : SmashNetwork::Infinity;
}

SmashAnswer PostSmashAccount(const std::string &path, const std::string &bearer, const std::string &json) {
    SmashAnswer answer;
    system::HttpStreamHandlers handlers;
    handlers.headers = {std::string("apikey: ") + kKey, "Content-Type: application/json", "Accept: application/json"};
    if (!bearer.empty()) handlers.headers.push_back("Authorization: Bearer " + bearer);
    handlers.patience = 15;
    handlers.on_data = [&](const char *data, size_t size) {
        answer.body.append(data, size);
        return answer.body.size() <= 256 * 1024;
    };
    const system::HttpStreamResult r = system::HttpPostStream(kService + path, json, handlers);
    answer.status = r.aborted ? 0 : r.status;
    if (!answer.status) log::Info("opensmash account: no answer ({})", r.error);
    return answer;
}

SmashReturn SmashReturnFrom(const std::string &line, const std::string &state) {
    SmashReturn out;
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

bool SmashSessionEnded(const SmashAnswer &answer) {
    if (answer.status != 400 && answer.status != 401) return false;
    const json::Doc doc(answer.body);
    const std::string code = json::Str(doc.Root(), "error_code");
    constexpr std::array<std::string_view, 6> over = {"refresh_token_not_found", "refresh_token_already_used", "session_not_found", "session_expired", "user_not_found", "user_banned"};
    return json::Str(doc.Root(), "error") == "invalid_grant" || std::find(over.begin(), over.end(), code) != over.end() ||
           (!code.empty() && json::Str(doc.Root(), "msg").starts_with("Invalid Refresh Token"));
}

OpenSmashAccount::OpenSmashAccount(std::unique_ptr<shares::ISecretStore> secrets, SmashAccountPost post, std::chrono::milliseconds patience)
    : secrets_(std::move(secrets)), post_(std::move(post)), patience_(patience) {
    if (const auto kept = Kept()) session_ = *kept, seen_ = kept->refresh, shown_.phase = Phase::SignedIn, shown_.name = kept->name;
}

OpenSmashAccount::~OpenSmashAccount() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
        if (cancelled_) *cancelled_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

GameAccountSnapshot OpenSmashAccount::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return shown_;
}

std::string OpenSmashAccount::AccountPage() const { return kAccountPage; }

void OpenSmashAccount::Work() {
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
void OpenSmashAccount::Do(std::function<void()> job) {
    jobs_.push_back(std::move(job));
    if (!worker_.joinable()) worker_ = std::thread([this] { Work(); });
    wake_.notify_all();
}

// ---- the session in the store: the refresh token, and the name it had

std::optional<OpenSmashAccount::Session> OpenSmashAccount::Kept() const {
    const auto kept = secrets_->Get(kKept);
    if (!kept) return std::nullopt;
    const size_t nl = kept->find('\n');
    Session session;
    session.refresh = kept->substr(0, nl);
    if (nl != std::string::npos) session.name = kept->substr(nl + 1);
    if (!Token(session.refresh)) return std::nullopt;
    return session;
}

void OpenSmashAccount::Keep(const Session &session) {
    if (secrets_->Put(kKept, session.refresh + "\n" + session.name)) seen_ = session.refresh;
    else log::Warning("opensmash account: the sign-in cannot be kept: it lasts until the launcher closes");
}

std::optional<OpenSmashAccount::Session> OpenSmashAccount::Newer() const {
    auto kept = Kept();
    return kept && kept->refresh != session_.refresh && kept->refresh != seen_ ? kept : std::nullopt;
}

void OpenSmashAccount::Forget(std::string error) {
    ++generation_;
    session_ = {}, seen_.clear();
    shown_ = {};
    shown_.error = std::move(error);
    secrets_->Erase(kKept);
}

// ---- signing in and out

std::string OpenSmashAccount::SignIn(SignInPages pages) {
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
    shown_.page = std::string(kSignInPage) + "?port=" + std::to_string(back->Port()) + "&state=" + state + "&provider=discord";
    Do([this, back, state, mine, cancelled = cancelled_, pages = std::move(pages)] {
        SmashReturn came;
        const auto end = back->Wait(
            [&](const std::string &line) {
                came = SmashReturnFrom(line, state);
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

void OpenSmashAccount::Fail(uint64_t mine, std::string error, std::string detail) {
    const std::lock_guard lock(mutex_);
    if (generation_ != mine) return;
    log::Info("opensmash account: the sign-in did not go through ({})", error);
    shown_ = {};
    shown_.error = std::move(error), shown_.detail = std::move(detail);
}

void OpenSmashAccount::FinishSignIn(const std::string &refresh, uint64_t mine) {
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
    log::Info("opensmash account: signed in{}", plays ? "" : ", but no ticket came for it");
}

void OpenSmashAccount::CancelSignIn() {
    const std::lock_guard lock(mutex_);
    if (shown_.phase != Phase::InBrowser) return;
    *cancelled_ = true;
    ++generation_;
    shown_ = {};
}

void OpenSmashAccount::SignOut() {
    const std::lock_guard lock(mutex_);
    if (cancelled_) *cancelled_ = true;
    Session was = session_;
    Forget({});
    log::Info("opensmash account: signed out");
    if (was.refresh.empty()) return;
    // here first; then the service is told of this computer's session alone (its own default is every one the account has)
    Do([this, was = std::move(was)]() mutable {
        const std::lock_guard asking(asking_);
        if (was.access.empty() || std::chrono::steady_clock::now() >= was.access_until) {
            const SmashAnswer answer = post_("/auth/v1/token?grant_type=refresh_token", {}, "{\"refresh_token\":\"" + was.refresh + "\"}");
            const json::Doc doc(answer.body);
            was.access = answer.status == 200 ? json::Str(doc.Root(), "access_token") : std::string();
        }
        if (Token(was.access)) post_("/auth/v1/logout?scope=local", was.access, "{}");
    });
}

// ---- the service

OpenSmashAccount::Got OpenSmashAccount::Renew(std::string refresh, uint64_t mine) {
    for (int attempt = 0;; ++attempt) {
        const SmashAnswer answer = post_("/auth/v1/token?grant_type=refresh_token", {}, "{\"refresh_token\":\"" + refresh + "\"}");
        if (SmashSessionEnded(answer)) {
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
            log::Info("opensmash account: the session was not renewed ({} {})", answer.status, json::Str(doc.Root(), "error_code"));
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

OpenSmashAccount::Ticket OpenSmashAccount::TicketFor(uint64_t mine) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        Session now;
        {
            const std::lock_guard lock(mutex_);
            if (generation_ != mine) return {{}, true};
            if (const auto newer = Newer()) session_ = *newer, seen_ = newer->refresh, shown_.name = newer->name;
            now = session_;
        }
        if (now.refresh.empty()) return {{}, true};
        if (now.access.empty() || std::chrono::steady_clock::now() >= now.access_until) {
            const Got got = Renew(now.refresh, mine);
            if (got == Got::Ended) {
                const std::lock_guard lock(mutex_);
                if (generation_ == mine) log::Info("opensmash account: the service ended the session"), Forget("ended");
                return {{}, true};
            }
            if (got == Got::NoAnswer) return {};
            const std::lock_guard lock(mutex_);
            now = session_;
        }
        const SmashAnswer answer = post_("/rest/v1/rpc/lobby_ticket", now.access, "{}");
        const std::lock_guard lock(mutex_);
        if (generation_ != mine) return {{}, true}; // signed out while it was on its way
        if (answer.status == 401 && attempt == 0) { // the access token ended early: a new one, once
            session_.access.clear();
            continue;
        }
        const json::Doc doc(answer.body); // the ticket alone, as a JSON text
        const std::string ticket = json::Str(doc.Root());
        if (answer.status != 200 || !SmashTicketFits(ticket)) {
            log::Info("opensmash account: no ticket ({} {})", answer.status, json::Str(doc.Root(), "code"));
            return {};
        }
        shown_.error.clear();
        if (const std::string name = NameOf(ticket); name != session_.name) {
            session_.name = shown_.name = name;
            Keep(session_);
        }
        return {ticket, false};
    }
    return {};
}

OpenSmashAccount::Ticket OpenSmashAccount::NewTicket() {
    const std::lock_guard asking(asking_);
    uint64_t mine;
    {
        const std::lock_guard lock(mutex_);
        mine = generation_;
        if (shown_.phase != Phase::SignedIn) return {{}, true};
    }
    return TicketFor(mine);
}

std::unique_ptr<OpenSmashAccount> MakeOpenSmashAccount(const fs::path &data_dir) {
    return std::make_unique<OpenSmashAccount>(std::make_unique<shares::SystemSecrets>(data_dir / "game-accounts", "infinity-launcher game account"));
}

} // namespace infinity::core::games
