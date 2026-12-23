#include "core/identity/SignInService.h"

#include <algorithm>

#include "core/log/Log.h"

namespace infinity::core::identity {

namespace log = core::log;
using Phase = SignInSnapshot::Phase;

SignInService::SignInService(IIdentityApi &api, IAccountStore &store, std::string device)
    : api_(api), store_(store), device_(std::move(device)) {}

SignInService::~SignInService() {
    if (worker_.joinable()) {
        worker_.request_stop();
        wake_.notify_all();
    }
}

void SignInService::Start() {
    Account account;
    const auto read = store_.Load(api_.Origin(), &account);
    {
        const std::lock_guard lock(mutex_);
        if (read == IAccountStore::Read::Found && !account.name.empty() && !account.secret.empty()) {
            state_.phase = Phase::SignedIn;
            state_.name = account.name;
            log::Info("sign-in: signed in as {} (kept on this computer)", account.name);
        } else if (read == IAccountStore::Read::Unreadable) {
            state_.error_code = "STORE_UNREADABLE";
            log::Warning("sign-in: the account store cannot be read");
        }
        Changed();
    }
    worker_ = std::jthread([this](std::stop_token stop) { Run(stop); });
}

SignInSnapshot SignInService::Snapshot() const {
    const std::lock_guard lock(mutex_);
    return state_;
}

void SignInService::BeginDiscord() {
    const std::lock_guard lock(mutex_);
    if (state_.phase != Phase::SignedOut) return;
    ++attempt_;
    const uint64_t revision = state_.revision;
    state_ = SignInSnapshot{};
    state_.phase = Phase::Starting;
    state_.revision = revision;
    Schedule(Job::Begin, {});
    Changed();
}

void SignInService::ChooseGamertag(const std::string &name) {
    const std::lock_guard lock(mutex_);
    if (state_.phase != Phase::Choosing) return;
    pending_name_ = name;
    state_.phase = Phase::Finishing;
    state_.error.clear(), state_.error_code.clear();
    Schedule(Job::Finish, {});
    Changed();
}

void SignInService::Cancel() {
    const std::lock_guard lock(mutex_);
    if (state_.phase == Phase::SignedIn || state_.phase == Phase::SignedOut) return;
    ++attempt_;
    job_ = Job::None;
    poll_token_.clear();
    state_.phase = Phase::SignedOut;
    state_.code.clear(), state_.url.clear(), state_.error.clear(), state_.error_code.clear();
    log::Info("sign-in: cancelled");
    Changed();
}

void SignInService::SignOut() { End(""); }

void SignInService::Lost(const std::string &why) { End(why); }

void SignInService::Renamed(const std::string &name) {
    const std::lock_guard lock(mutex_);
    Account account;
    if (state_.phase != Phase::SignedIn || name.empty() || state_.name == name) return;
    if (store_.Load(api_.Origin(), &account) != IAccountStore::Read::Found || account.name != state_.name) return;
    account.name = name;
    if (!store_.Save(api_.Origin(), account)) return; // it is asked for by the old name again, and told again
    log::Info("sign-in: {} is called {} now", state_.name, name);
    state_.name = name;
    Changed();
}

void SignInService::End(const std::string &why) {
    std::string name;
    {
        const std::lock_guard lock(mutex_);
        if (state_.phase != Phase::SignedIn) return;
        name = state_.name;
    }
    const bool removed = store_.Remove(api_.Origin(), name);
    const std::lock_guard lock(mutex_);
    ++attempt_;
    const uint64_t revision = state_.revision;
    state_ = SignInSnapshot{};
    state_.revision = revision;
    state_.error_code = !why.empty() ? why : removed ? "" : "STORE_WRITE";
    log::Info("sign-in: {} signed out{}{}", name, why.empty() ? "" : " (" + why + ")", removed ? "" : " (the store could not be written)");
    Changed();
}

void SignInService::Changed() {
    ++state_.revision;
    wake_.notify_all();
}

void SignInService::Schedule(Job job, Clock::duration after) {
    job_ = job;
    job_at_ = Clock::now() + after;
    wake_.notify_all();
}

void SignInService::Run(std::stop_token stop) {
    std::unique_lock lock(mutex_);
    while (!stop.stop_requested()) {
        if (job_ == Job::None) {
            wake_.wait(lock, stop, [this] { return job_ != Job::None; });
            continue;
        }
        if (Clock::now() < job_at_) {
            const auto at = job_at_;
            wake_.wait_until(lock, stop, at, [this, at] { return job_ == Job::None || job_at_ != at; });
            continue;
        }
        const Job job = job_;
        job_ = Job::None;
        const std::string name = pending_name_;
        lock.unlock();
        switch (job) {
        case Job::Begin: DoBegin(); break;
        case Job::Poll: DoPoll(); break;
        case Job::Finish: DoFinish(name); break;
        case Job::None: break;
        }
        lock.lock();
    }
}

void SignInService::DoBegin() {
    uint64_t attempt;
    {
        const std::lock_guard lock(mutex_);
        attempt = attempt_;
    }
    const auto r = api_.BeginDiscordSignIn(device_);
    const std::lock_guard lock(mutex_);
    if (attempt != attempt_) return;
    if (!r.status.Ok()) {
        state_.phase = Phase::SignedOut;
        Fail(r.status);
        return;
    }
    poll_token_ = r.value.poll_token;
    interval_ = std::chrono::seconds(std::clamp(r.value.interval, 1, 30));
    expires_at_ = Clock::now() + std::chrono::seconds(std::clamp(r.value.expires_in, 30, 3600));
    state_.phase = Phase::Waiting;
    state_.code = r.value.code;
    state_.url = r.value.url;
    state_.offline = false;
    log::Info("sign-in: code {} shown", r.value.code);
    Schedule(Job::Poll, interval_);
    Changed();
}

void SignInService::DoPoll() {
    uint64_t attempt;
    std::string token;
    {
        const std::lock_guard lock(mutex_);
        attempt = attempt_;
        token = poll_token_;
        if (Clock::now() > expires_at_) {
            state_.phase = Phase::SignedOut;
            state_.error_code = "EXPIRED";
            state_.error.clear();
            Changed();
            return;
        }
    }
    const auto r = api_.PollDiscordSignIn(token);
    const std::lock_guard lock(mutex_);
    if (attempt != attempt_) return;
    if (!r.status.Ok()) {
        if (r.status.Offline() || r.status.status >= 500 || r.status.status == 429) { // try again: the page stays up
            state_.offline = r.status.Offline();
            const auto wait = std::max<std::chrono::seconds>(interval_, std::chrono::seconds(r.status.retry_after));
            Schedule(Job::Poll, wait);
            Changed();
            return;
        }
        state_.phase = Phase::SignedOut;
        Fail(r.status);
        return;
    }
    state_.offline = false;
    Apply(r.value);
}

void SignInService::DoFinish(const std::string &name) {
    uint64_t attempt;
    std::string token;
    {
        const std::lock_guard lock(mutex_);
        attempt = attempt_;
        token = poll_token_;
    }
    const auto r = api_.FinishDiscordSignIn(token, name);
    const std::lock_guard lock(mutex_);
    if (attempt != attempt_) return;
    if (!r.status.Ok()) { // a refused name: choose again, with the reason
        state_.phase = Phase::Choosing;
        Fail(r.status);
        return;
    }
    Apply(r.value);
}

// Under lock.
void SignInService::Apply(const SignInProgress &p) {
    using State = SignInProgress::State;
    switch (p.state) {
    case State::Waiting:
    case State::Confirming:
        state_.phase = p.state == State::Waiting ? Phase::Waiting : Phase::Confirming;
        Schedule(Job::Poll, interval_);
        break;
    case State::Choose:
        state_.phase = Phase::Choosing;
        state_.suggested = p.suggested;
        state_.discord_name = p.discord_name;
        state_.avatar_url = p.avatar_url;
        break;
    case State::Done: {
        Account account;
        account.name = p.name;
        account.secret = p.secret;
        account.discord = true;
        // the same gamertag again: what it accepted stands (the provider's word comes with the next presence)
        if (Account kept; store_.Load(api_.Origin(), &kept) == IAccountStore::Read::Found && kept.name == p.name)
            account.consent = kept.consent, account.privacy_version = kept.privacy_version;
        if (!store_.Save(api_.Origin(), account)) log::Warning("sign-in: the account could not be kept on this computer");
        state_.phase = Phase::SignedIn;
        state_.name = p.name;
        state_.avatar_url = p.avatar_url;
        state_.code.clear(), state_.url.clear(), poll_token_.clear();
        log::Info("sign-in: signed in as {}{}", p.name, p.created ? " (a new gamertag)" : "");
        break;
    }
    case State::Failed:
        state_.phase = Phase::SignedOut;
        state_.error_code = p.code;
        state_.error = p.message;
        log::Warning("sign-in: refused: {} {}", p.code, p.message);
        break;
    }
    Changed();
}

// Under lock.
void SignInService::Fail(const ApiStatus &status) {
    state_.offline = status.Offline();
    state_.error_code = status.Offline() ? "OFFLINE" : status.code;
    state_.error = status.message;
    log::Warning("sign-in: {} {} {}", status.status, status.code, status.message);
    Changed();
}

} // namespace infinity::core::identity
