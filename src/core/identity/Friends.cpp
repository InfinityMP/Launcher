#include "core/identity/Friends.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>

#include "core/log/Log.h"

namespace infinity::core::identity {

namespace log = core::log;
using Phase = FriendsSnapshot::Phase;
using Action = IIdentityApi::FriendAction;

struct FriendsService::Shared {
    std::shared_ptr<IIdentityApi> api; // shared: a poll in flight may outlive the application's own hold
    // the sign-in and the store belong to the application: touched only under life, never once stopped
    std::mutex life;
    bool stopped = false;
    IAccountStore *store = nullptr;
    ISignIn *signin = nullptr;
    IGamesKey *games = nullptr;

    std::atomic<bool> stop{false};
    mutable std::mutex m;
    std::condition_variable cv;
    FriendsSnapshot snap;
    std::string token;
    bool quiet_wanted = false, quiet = false; // Quiet's, and what the session with this token is
    // what the action thread runs with the presence token (a friend's request, the consent)
    std::deque<std::function<void(const std::string &token)>> actions;
    ConsentSnapshot consent;

    void SetConsent(const std::function<void(ConsentSnapshot &)> &change) {
        const std::lock_guard lock(m);
        change(consent);
        ++consent.revision;
    }
    // the account kept with its consent, for every game that reads the shared store
    void KeepConsent(const std::string &version) {
        const std::lock_guard lock(life);
        if (stopped) return;
        Account account;
        if (store->Load(api->Origin(), &account) != IAccountStore::Read::Found) return;
        if (account.consent && account.privacy_version == version) return;
        account.consent = true;
        account.privacy_version = version;
        store->Save(api->Origin(), account);
    }
    // after a sign-in: what the provider says of the consent; the policy fetched when it is asked for
    void CheckConsent(const Presence &p) {
        if (!p.privacy_known) return SetConsent([](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::NotNeeded; });
        if (p.privacy_accepted) {
            KeepConsent(p.privacy_version);
            return SetConsent([](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::NotNeeded; });
        }
        SetConsent([](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::Loading; });
        auto policy = api->Privacy();
        SetConsent([&](ConsentSnapshot &c) {
            c.phase = policy.status.Ok() ? ConsentSnapshot::Phase::Needed : ConsentSnapshot::Phase::Failed;
            c.policy = std::move(policy.value);
            c.error = policy.status.code;
        });
    }

    // After a sign-in with the player's own key: the games have one that only plays. A key the provider lost (it was
    // restored from a backup) is made anew; one that makes none leaves the games the player's own, as before.
    void KeepOwnKey(const Account &account, const std::string &presence) {
        if (!games || !SecretIsOurs(account)) return;
        const auto listed = api->PlayKeys(presence);
        if (!listed.status.Ok() && listed.status.status != 404) return; // the next sign-in asks again
        std::string now;
        {
            const std::lock_guard lock(life);
            if (stopped) return;
            if (listed.status.status == 404) {
                if (games->GiveOwn(api->Origin())) log::Info("sign-in: the provider makes no keys that only play: the games use the player's own");
                return;
            }
            now = games->GamesKey(api->Origin());
        }
        if (std::find(listed.value.begin(), listed.value.end(), DeviceKeyId(now)) != listed.value.end()) return;
        const auto made = api->MakePlayKey(presence);
        const std::lock_guard lock(life);
        if (stopped) return;
        if (made.status.Ok() && games->GiveGames(api->Origin(), account.secret, made.value)) log::Info("sign-in: the games sign in with a key that only plays");
        else log::Warning("sign-in: no key for the games ({} {}): they use the one they have", made.status.status, made.status.code);
    }

    void Set(const std::function<void(FriendsSnapshot &)> &change) {
        const std::lock_guard lock(m);
        change(snap);
        ++snap.revision;
    }
    // waits ms, or less when stopping (or an action arrives, for the action thread)
    void Pause(int ms) {
        std::unique_lock lock(m);
        cv.wait_for(lock, std::chrono::milliseconds(ms), [this] { return stop.load(); });
    }

    // what signs in: the account kept for the provider, while the launcher is signed in
    // The kept account refused for good (by the provider's own codes, never a status alone: a route missing answers 404
    // too): "" when a retry may still work.
    static std::string LostWhy(const ApiStatus &s) {
        if (s.status == 404 && s.code == "PROFILE_NOT_FOUND") return "ACCOUNT_GONE"; // deleted (Discord, or unused)
        if ((s.status == 401 || s.status == 403) && s.code == "PIN_WRONG") return "PIN_CHANGED";
        if (s.status == 403 && s.code == "BANNED") return "BANNED";
        if (s.status == 403 && s.code == "ACCOUNT_DELETED") return "ACCOUNT_DELETED"; // soft-deleted: Discord restores it
        return "";
    }
    void Lose(const std::string &why) {
        const std::lock_guard lock(life);
        if (!stopped) signin->Lost(why);
    }

    bool Credentials(Account *account) {
        const std::lock_guard lock(life);
        if (stopped) return false;
        if (signin->Snapshot().phase != SignInSnapshot::Phase::SignedIn) return false;
        return store->Load(api->Origin(), account) == IAccountStore::Read::Found && !account->name.empty();
    }

    void Poll() {
        std::string cursor;
        int backoff = 2000;
        while (!stop) {
            Account account;
            if (!Credentials(&account)) {
                if (snap.phase != Phase::Off) {
                    Set([](FriendsSnapshot &s) {
                        FriendsSnapshot off;
                        off.revision = s.revision;
                        off.acted = s.acted;
                        s = off;
                    });
                    SetConsent([](ConsentSnapshot &c) {
                        ConsentSnapshot off;
                        off.revision = c.revision;
                        c = off;
                    });
                    const std::lock_guard lock(m);
                    token.clear();
                }
                cursor.clear();
                Pause(1000);
                continue;
            }
            std::string current;
            {
                const std::lock_guard lock(m);
                current = token;
            }
            if (current.empty()) {
                if (snap.phase == Phase::Off) Set([](FriendsSnapshot &s) { s.phase = Phase::Connecting; });
                bool quietly = false;
                {
                    const std::lock_guard lock(m);
                    quietly = quiet_wanted;
                }
                const auto presence = api->StartPresence(account.name, account.secret, quietly);
                if (stop) return;
                if (!presence.status.Ok()) {
                    log::Warning("friends: sign-in {} {}", presence.status.status, presence.status.code);
                    if (const std::string why = LostWhy(presence.status); !why.empty()) {
                        Lose(why); // no retry brings the account back: signed out, saying why
                        continue;
                    }
                    Set([](FriendsSnapshot &s) { s.phase = Phase::Offline; });
                    Pause(backoff);
                    backoff = std::min(backoff * 2, 60000);
                    continue;
                }
                {
                    const std::lock_guard lock(m);
                    token = current = presence.value.token;
                    quiet = quietly;
                    if (quiet_wanted != quiet) actions.emplace_back([this](const std::string &) { SwitchSession(); }); // changed meanwhile
                }
                cv.notify_all();
                if (const std::string &name = presence.value.name; !name.empty() && name != account.name) {
                    const std::lock_guard lock(life);
                    if (stopped) return;
                    signin->Renamed(name);
                }
                CheckConsent(presence.value);
                KeepOwnKey(account, current);
                if (stop) return;
            }
            auto list = api->Friends(current, cursor);
            if (stop) return;
            if (list.status.status == 401) { // the presence ended (expired, or signed out elsewhere): again
                const std::lock_guard lock(m);
                if (token == current) token.clear(); // else another session is in its place (SwitchSession)
                cursor.clear();
                continue;
            }
            if (!list.status.Ok()) {
                Set([](FriendsSnapshot &s) { s.phase = Phase::Offline; });
                cursor.clear();
                Pause(backoff);
                backoff = std::min(backoff * 2, 60000);
                continue;
            }
            backoff = 2000;
            FriendsService::Sort(list.value.friends);
            ApiResult<std::vector<Invitation>> invited;
            if (list.value.invited) invited = api->Invitations(current);
            if (stop) return;
            Set([&](FriendsSnapshot &s) {
                if (!list.value.invited || invited.status.Ok()) s.invitations = std::move(invited.value);
                s.phase = Phase::Online;
                s.friends = std::move(list.value.friends);
                s.incoming = std::move(list.value.incoming);
                s.outgoing = std::move(list.value.outgoing);
                if (!list.value.my_avatar_url.empty()) s.my_avatar_url = list.value.my_avatar_url;
            });
            cursor = list.value.cursor;
            bool again = false;
            {
                const std::lock_guard lock(m);
                again = !token.empty() && quiet != quiet_wanted && actions.empty(); // a switch that did not go through
                if (again) actions.emplace_back([this](const std::string &) { SwitchSession(); });
            }
            if (again) cv.notify_all();
        }
    }

    // The session of the other kind in the place of this one, begun before this one ends: at no moment is there none. On the
    // action thread. One that does not begin leaves the one there is; the poll asks for it again after its next answer.
    void SwitchSession() {
        while (!stop) {
            std::string old;
            bool want = false;
            {
                const std::lock_guard lock(m);
                if (token.empty() || quiet == quiet_wanted) return;
                old = token, want = quiet_wanted;
            }
            Account account;
            if (!Credentials(&account)) return;
            const auto next = api->StartPresence(account.name, account.secret, want);
            if (!next.status.Ok()) return log::Warning("friends: the session stays as it is ({} {})", next.status.status, next.status.code);
            std::string ends = old;
            {
                const std::lock_guard lock(m);
                if (token == old) token = next.value.token, quiet = want;
                else ends = next.value.token; // the poll signed in anew, or the player signed out
            }
            api->EndPresence(ends);
        }
    }

    void Act() {
        while (!stop) {
            std::function<void(const std::string &)> next;
            std::string current;
            {
                std::unique_lock lock(m);
                cv.wait(lock, [this] { return stop.load() || !actions.empty(); });
                if (stop) return;
                next = std::move(actions.front());
                actions.pop_front();
                current = token;
            }
            next(current);
        }
    }
};

namespace {

// A friend's action on the action thread: its refusal (or OFFLINE) kept for the sidebar.
void Queue(const std::shared_ptr<FriendsService::Shared> &s, Action action, const std::string &name) {
    {
        const std::lock_guard lock(s->m);
        s->actions.emplace_back([s = s.get(), action, name](const std::string &token) {
            if (token.empty()) return s->Set([](FriendsSnapshot &f) { f.error_code = "OFFLINE", ++f.acted; });
            const ApiStatus r = s->api->ActOnFriend(token, action, name);
            s->Set([&](FriendsSnapshot &f) {
                f.error_code = r.Ok() ? std::string() : (r.code.empty() ? "OFFLINE" : r.code);
                ++f.acted;
            });
        });
    }
    s->cv.notify_all();
}

} // namespace

FriendsService::FriendsService(std::shared_ptr<IIdentityApi> api, IAccountStore &store, ISignIn &signin, IGamesKey *games)
    : shared_(std::make_shared<Shared>()) {
    shared_->api = std::move(api);
    shared_->store = &store;
    shared_->signin = &signin;
    shared_->games = games;
}

FriendsService::~FriendsService() {
    {
        const std::lock_guard lock(shared_->life);
        shared_->stopped = true;
    }
    shared_->stop = true;
    shared_->cv.notify_all();
}

void FriendsService::Start() {
    // detached, each with its own hold on the shared state: a long poll (up to 35 s) never holds up closing the launcher
    std::thread([s = shared_] { s->Poll(); }).detach();
    std::thread([s = shared_] { s->Act(); }).detach();
}

void FriendsService::Quiet(bool on) {
    {
        const std::lock_guard lock(shared_->m);
        if (shared_->quiet_wanted == on) return;
        shared_->quiet_wanted = on;
        shared_->actions.emplace_back([s = shared_.get()](const std::string &) { s->SwitchSession(); });
    }
    shared_->cv.notify_all();
}

FriendsSnapshot FriendsService::Snapshot() const {
    const std::lock_guard lock(shared_->m);
    return shared_->snap;
}

void FriendsService::Request(const std::string &name) { Queue(shared_, Action::Request, name); }

void FriendsService::Accept(const std::string &name) { Queue(shared_, Action::Accept, name); }

void FriendsService::Remove(const std::string &name) { Queue(shared_, Action::Remove, name); }

ConsentSnapshot FriendsService::Consent() const {
    const std::lock_guard lock(shared_->m);
    return shared_->consent;
}

void FriendsService::AcceptPrivacy() {
    const std::lock_guard lock(shared_->m);
    if (shared_->consent.phase != ConsentSnapshot::Phase::Needed && shared_->consent.phase != ConsentSnapshot::Phase::Failed) return;
    const std::string version = shared_->consent.policy.version;
    shared_->consent.phase = ConsentSnapshot::Phase::Accepting;
    ++shared_->consent.revision;
    shared_->actions.emplace_back([s = shared_.get(), version](const std::string &token) {
        const ApiStatus r = token.empty() ? ApiStatus{} : s->api->AcceptPrivacy(token, version);
        if (r.Ok()) {
            s->KeepConsent(version);
            log::Info("privacy: the policy {} accepted", version.substr(0, 12));
            return s->SetConsent([](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::NotNeeded; });
        }
        log::Warning("privacy: the consent was refused ({} {})", r.status, r.code);
        if (r.code == "PRIVACY_VERSION") { // the policy changed while it was read: the new one
            auto policy = s->api->Privacy();
            if (policy.status.Ok())
                return s->SetConsent([&](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::Needed, c.policy = std::move(policy.value); });
        }
        s->SetConsent([&](ConsentSnapshot &c) { c.phase = ConsentSnapshot::Phase::Failed, c.error = r.code.empty() ? "OFFLINE" : r.code; });
    });
    shared_->cv.notify_all();
}

namespace {

// A call with the session's presence token on the caller's thread: NOT_SIGNED_IN without one; a 401 ends the token,
// and the poll signs in again.
template <typename Call> auto WithToken(FriendsService::Shared &shared, Call &&call) -> decltype(call(std::string())) {
    std::string token;
    {
        const std::lock_guard lock(shared.m);
        token = shared.token;
    }
    if (token.empty()) {
        decltype(call(std::string())) none;
        if constexpr (std::is_same_v<decltype(none), ApiStatus>) none.code = "NOT_SIGNED_IN";
        else none.status.code = "NOT_SIGNED_IN";
        return none;
    }
    auto r = call(token);
    int status = 0;
    if constexpr (std::is_same_v<decltype(r), ApiStatus>) status = r.status;
    else status = r.status.status;
    if (status == 401) {
        const std::lock_guard lock(shared.m);
        if (shared.token == token) shared.token.clear();
        shared.cv.notify_all();
    }
    return r;
}

} // namespace

ApiResult<std::string> FriendsService::IdentityToken(const std::string &aud) {
    return WithToken(*shared_, [&](const std::string &token) { return shared_->api->IdentityToken(token, aud); });
}

ApiResult<PlayerCard> FriendsService::Player(const std::string &name) {
    return WithToken(*shared_, [&](const std::string &token) { return shared_->api->Player(token, name); });
}

ApiStatus FriendsService::SetFriendsVisibility(const std::string &visibility) {
    return WithToken(*shared_, [&](const std::string &token) { return shared_->api->SetFriendsVisibility(token, visibility); });
}

void FriendsService::Sort(std::vector<FriendEntry> &friends) {
    auto rank = [](FriendEntry::State s) { return s == FriendEntry::State::Playing ? 0 : s == FriendEntry::State::Online ? 1 : 2; };
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    std::stable_sort(friends.begin(), friends.end(), [&](const FriendEntry &a, const FriendEntry &b) {
        if (rank(a.state) != rank(b.state)) return rank(a.state) < rank(b.state);
        return lower(a.name) < lower(b.name);
    });
}

} // namespace infinity::core::identity
