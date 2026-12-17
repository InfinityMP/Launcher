#include "core/identity/Friends.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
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

    std::atomic<bool> stop{false};
    mutable std::mutex m;
    std::condition_variable cv;
    FriendsSnapshot snap;
    std::string token;
    std::deque<std::pair<Action, std::string>> actions;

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
                        s = off;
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
                const auto presence = api->StartPresence(account.name, account.secret);
                if (stop) return;
                if (!presence.status.Ok()) {
                    log::Warning("friends: sign-in {} {}", presence.status.status, presence.status.code);
                    Set([](FriendsSnapshot &s) { s.phase = Phase::Offline; });
                    Pause(backoff);
                    backoff = std::min(backoff * 2, 60000);
                    continue;
                }
                const std::lock_guard lock(m);
                token = current = presence.value.token;
            }
            auto list = api->Friends(current, cursor);
            if (stop) return;
            if (list.status.status == 401) { // the presence ended (expired, or signed out elsewhere): again
                const std::lock_guard lock(m);
                token.clear();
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
            Set([&](FriendsSnapshot &s) {
                s.phase = Phase::Online;
                s.friends = std::move(list.value.friends);
                s.incoming = std::move(list.value.incoming);
                s.outgoing = std::move(list.value.outgoing);
                if (!list.value.my_avatar_url.empty()) s.my_avatar_url = list.value.my_avatar_url;
            });
            cursor = list.value.cursor;
        }
    }

    void Act() {
        while (!stop) {
            std::pair<Action, std::string> next;
            std::string current;
            {
                std::unique_lock lock(m);
                cv.wait(lock, [this] { return stop.load() || !actions.empty(); });
                if (stop) return;
                next = std::move(actions.front());
                actions.pop_front();
                current = token;
            }
            if (current.empty()) {
                Set([](FriendsSnapshot &s) { s.error_code = "OFFLINE"; });
                continue;
            }
            const ApiStatus r = api->ActOnFriend(current, next.first, next.second);
            if (stop) return;
            Set([&](FriendsSnapshot &s) { s.error_code = r.Ok() ? std::string() : (r.code.empty() ? "OFFLINE" : r.code); });
        }
    }
};

FriendsService::FriendsService(std::shared_ptr<IIdentityApi> api, IAccountStore &store, ISignIn &signin)
    : shared_(std::make_shared<Shared>()) {
    shared_->api = std::move(api);
    shared_->store = &store;
    shared_->signin = &signin;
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

FriendsSnapshot FriendsService::Snapshot() const {
    const std::lock_guard lock(shared_->m);
    return shared_->snap;
}

void FriendsService::Request(const std::string &name) {
    {
        const std::lock_guard lock(shared_->m);
        shared_->actions.emplace_back(Action::Request, name);
    }
    shared_->cv.notify_all();
}

void FriendsService::Accept(const std::string &name) {
    {
        const std::lock_guard lock(shared_->m);
        shared_->actions.emplace_back(Action::Accept, name);
    }
    shared_->cv.notify_all();
}

void FriendsService::Remove(const std::string &name) {
    {
        const std::lock_guard lock(shared_->m);
        shared_->actions.emplace_back(Action::Remove, name);
    }
    shared_->cv.notify_all();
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
