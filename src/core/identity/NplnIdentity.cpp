#include "core/identity/NplnIdentity.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "core/games/JsonRead.h"
#include "core/identity/FriendsAnswer.h"

extern "C" {
#include "online/store.h"
#include "plat_http.h"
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
    // the origin is an Identity Provider, never a seat server: its account routes are /identity/v1/... (the tag says
    // so). seatapi_accounts_base(origin, origin) would read a server naming itself as local, and send them to /seat/v1/.
    accounts_ = origin_ + SEATAPI_IDENTITY_TAG;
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
    result.value.privacy_known = out.privacy_known != 0;
    result.value.privacy_accepted = out.privacy_accepted != 0;
    result.value.privacy_enforced = out.privacy_enforced != 0;
    result.value.privacy_version = out.privacy_version;
    return result;
}

ApiResult<PrivacyPolicy> NplnIdentityApi::Privacy() {
    std::string text(64 * 1024, '\0');
    SeatApiPrivacy out{};
    ApiResult<PrivacyPolicy> result;
    result.status = ToStatus(seatapi_privacy_get(accounts_.c_str(), text.data(), text.size(), &out));
    text.resize(std::char_traits<char>::length(text.c_str()));
    result.value.text = std::move(text);
    result.value.version = out.version;
    result.value.enforced = out.enforced != 0;
    return result;
}

ApiStatus NplnIdentityApi::AcceptPrivacy(const std::string &presence_token, const std::string &version) {
    return ToStatus(seatapi_privacy_put(accounts_.c_str(), presence_token.c_str(), 1, version.c_str()));
}

ApiResult<std::string> NplnIdentityApi::IdentityToken(const std::string &presence_token, const std::string &aud) {
    char token[1100] = {};
    ApiResult<std::string> result;
    result.status = ToStatus(seatapi_identity_token(accounts_.c_str(), presence_token.c_str(), aud.c_str(), token, sizeof token));
    if (result.status.Ok()) result.value = token;
    return result;
}

ApiStatus NplnIdentityApi::EndPresence(const std::string &token) { return ToStatus(seatapi_presence_end(accounts_.c_str(), token.c_str())); }

namespace {

FriendEntry ToEntry(const SeatApiFriend &f) {
    FriendEntry e;
    e.name = f.name;
    const std::string state = f.state;
    e.state = state == "playing" ? FriendEntry::State::Playing : state == "online" ? FriendEntry::State::Online : FriendEntry::State::Offline;
    e.game = f.game;
    e.game_name = f.game_name;
    e.avatar_url = f.avatar_url;
    return e;
}

} // namespace

// Asked for here, not with seatapi_friends_wait: that one keeps nothing of where a friend plays.
ApiResult<FriendList> NplnIdentityApi::Friends(const std::string &token, const std::string &since) {
    constexpr size_t kMost = 128 * 1024;              // 100 friends who play (some 600 bytes each) and 100 requests
    constexpr int kAtOnce = 10000, kWaiting = 35000;  // the provider holds a request with since for about 25 s
    const std::string url = origin_ + "/identity/v1/friends" + (since.empty() ? "" : "?since=" + since);
    std::string text(kMost, '\0');
    const PlatHttpResult got = plat_http("GET", url.c_str(), token.c_str(), nullptr, text.data(), text.size(), since.empty() ? kAtOnce : kWaiting);
    text.resize(std::min(got.length, text.size()));
    ApiResult<FriendList> result;
    result.status.status = got.status;
    result.status.retry_after = got.retry_after;
    if (got.status == 0) {
        result.status.code = "OFFLINE", result.status.message = plat_http_error();
    } else if (got.status != 200) {
        const core::games::json::Doc doc(text);
        yyjson_val *error = core::games::json::Get(doc.Root(), "error");
        result.status.code = core::games::json::Str(error, "code"), result.status.message = core::games::json::Str(error, "message");
    } else if (auto list = ParseFriends(text)) {
        result.value = std::move(*list);
    } else {
        result.status = {0, 0, "BAD_ANSWER", "not a list of friends"}; // a page of the network's own, as a hotel's
    }
    return result;
}

ApiStatus NplnIdentityApi::ActOnFriend(const std::string &token, FriendAction action, const std::string &name) {
    switch (action) {
    case FriendAction::Request: return ToStatus(seatapi_friend_request(accounts_.c_str(), token.c_str(), name.c_str()));
    case FriendAction::Accept: return ToStatus(seatapi_friend_accept(accounts_.c_str(), token.c_str(), name.c_str()));
    case FriendAction::Remove: break;
    }
    return ToStatus(seatapi_friend_remove(accounts_.c_str(), token.c_str(), name.c_str()));
}

ApiResult<PlayerCard> NplnIdentityApi::Player(const std::string &token, const std::string &name) {
    auto out = std::make_unique<SeatApiPlayer>(); // about 50 KB: on the heap
    ApiResult<PlayerCard> result;
    result.status = ToStatus(seatapi_player(accounts_.c_str(), token.c_str(), name.empty() ? nullptr : name.c_str(), out.get()));
    if (!result.status.Ok()) return result;
    PlayerCard &card = result.value;
    card.name = out->name, card.avatar_url = out->avatar_url, card.relation = out->relation;
    card.online = out->online;
    card.playing = out->playing != 0;
    card.game = out->game, card.game_name = out->game_name;
    card.friends_visibility = out->friends_visibility;
    card.friends_shown = out->friends_shown != 0;
    for (int i = 0; i < out->nfriends; ++i) card.friends.push_back(ToEntry(out->friends[i]));
    return result;
}

ApiStatus NplnIdentityApi::SetFriendsVisibility(const std::string &token, const std::string &visibility) {
    return ToStatus(seatapi_friends_visibility(accounts_.c_str(), token.c_str(), visibility.c_str()));
}

SharedAccountStore::SharedAccountStore(const std::string &dir) {
    if (!dir.empty()) store_set_dir(dir.c_str());
}

IAccountStore::Read SharedAccountStore::Load(const std::string &origin, Account *out) {
    StoreAccount a{};
    const int got = store_get(origin.c_str(), &a);
    if (got < 0) return Read::Unreadable;
    if (got == 0) {
        *out = Account{};
        out->signed_out = a.out ? a.out_name : "";
        return Read::None;
    }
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
