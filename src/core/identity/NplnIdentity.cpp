#include "core/identity/NplnIdentity.h"

#include <cstring>

extern "C" {
#include "online/store.h"
#include "seatapi.h"
}

namespace infinity::core::identity {

namespace {

ApiStatus ToStatus(const SeatApiResult &r) {
    ApiStatus s;
    s.status = r.status;
    s.retry_after = r.retry_after;
    s.code = r.code;
    s.message = r.message;
    return s;
}

SignInProgress ToProgress(const SeatApiSigninState &in) {
    SignInProgress p;
    switch (in.state) {
    case SEATAPI_SIGNIN_CONFIRMING: p.state = SignInProgress::State::Confirming; break;
    case SEATAPI_SIGNIN_CHOOSE: p.state = SignInProgress::State::Choose; break;
    case SEATAPI_SIGNIN_DONE: p.state = SignInProgress::State::Done; break;
    case SEATAPI_SIGNIN_FAILED: p.state = SignInProgress::State::Failed; break;
    default: p.state = SignInProgress::State::Waiting; break;
    }
    p.suggested = in.suggested;
    p.discord_name = in.discord_name;
    p.avatar_url = in.avatar_url;
    p.name = in.name;
    p.secret = in.secret;
    p.created = in.created != 0;
    p.code = in.code;
    p.message = in.message;
    p.gamertag = in.gamertag;
    return p;
}

template <std::size_t N> void Copy(char (&out)[N], const std::string &in) {
    std::strncpy(out, in.c_str(), N - 1);
    out[N - 1] = '\0';
}

} // namespace

NplnIdentityApi::NplnIdentityApi(const std::string &origin) {
    char base[300] = {};
    origin_ = seatapi_base(origin.c_str(), base, sizeof base) ? base : origin;
    char accounts[320] = {};
    accounts_ = seatapi_accounts_base(origin_.c_str(), origin_.c_str(), accounts, sizeof accounts) ? accounts
                                                                                                   : origin_ + SEATAPI_IDENTITY_TAG;
}

ApiResult<DiscordSignIn> NplnIdentityApi::BeginDiscordSignIn(const std::string &device) {
    SeatApiSignin out{};
    ApiResult<DiscordSignIn> result;
    result.status = ToStatus(seatapi_signin_begin(accounts_.c_str(), device.empty() ? nullptr : device.c_str(), &out));
    result.value.code = out.code;
    result.value.url = out.url;
    result.value.poll_token = out.poll_token;
    if (out.expires_in > 0) result.value.expires_in = out.expires_in;
    if (out.interval > 0) result.value.interval = out.interval;
    return result;
}

ApiResult<SignInProgress> NplnIdentityApi::PollDiscordSignIn(const std::string &poll_token) {
    SeatApiSigninState out{};
    ApiResult<SignInProgress> result;
    result.status = ToStatus(seatapi_signin_poll(accounts_.c_str(), poll_token.c_str(), &out));
    result.value = ToProgress(out);
    return result;
}

ApiResult<SignInProgress> NplnIdentityApi::FinishDiscordSignIn(const std::string &poll_token, const std::string &gamertag) {
    SeatApiSigninState out{};
    ApiResult<SignInProgress> result;
    result.status = ToStatus(seatapi_signin_finish(accounts_.c_str(), poll_token.c_str(), gamertag.c_str(), &out));
    result.value = ToProgress(out);
    return result;
}

ApiResult<Presence> NplnIdentityApi::StartPresence(const std::string &name, const std::string &secret) {
    SeatApiPresence out{};
    ApiResult<Presence> result;
    result.status = ToStatus(seatapi_sign_in(accounts_.c_str(), name.c_str(), secret.c_str(), &out));
    result.value.token = out.token;
    result.value.name = out.name[0] ? out.name : name;
    return result;
}

ApiStatus NplnIdentityApi::EndPresence(const std::string &token) { return ToStatus(seatapi_presence_end(accounts_.c_str(), token.c_str())); }

SharedAccountStore::SharedAccountStore(const std::string &dir) {
    if (!dir.empty()) store_set_dir(dir.c_str());
}

IAccountStore::Read SharedAccountStore::Load(const std::string &origin, Account *out) {
    StoreAccount a{};
    const int got = store_get(origin.c_str(), &a);
    if (got < 0) return Read::Unreadable;
    if (got == 0) return Read::None;
    out->name = a.name;
    out->secret = a.pin;
    out->discord = a.discord != 0;
    out->consent = a.consent != 0;
    out->privacy_version = a.privacy;
    return Read::Found;
}

bool SharedAccountStore::Save(const std::string &origin, const Account &account) {
    StoreAccount a{};
    Copy(a.name, account.name);
    Copy(a.pin, account.secret);
    Copy(a.privacy, account.privacy_version);
    a.consent = account.consent ? 1 : 0;
    a.discord = account.discord ? 1 : 0;
    return store_put(origin.c_str(), &a) == 1;
}

bool SharedAccountStore::Remove(const std::string &origin, const std::string &name) { return store_remove(origin.c_str(), name.c_str()) == 1; }

} // namespace infinity::core::identity
