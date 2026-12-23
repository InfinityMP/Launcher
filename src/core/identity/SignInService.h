#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#include "core/identity/AccountStore.h"
#include "core/identity/IdentityApi.h"
#include "core/identity/SignIn.h"

namespace infinity::core::identity {

// Signs the player in with Discord through the Identity Provider and keeps the account in the shared store.
// The calls run on a thread of its own (a sign-in waits up to 10 minutes); every public function only changes
// state and wakes that thread, so the UI never waits.
class SignInService final : public ISignIn {
  public:
    using Clock = std::chrono::steady_clock;
    // device: what the provider shows the player as this device ("Infinity Launcher").
    SignInService(IIdentityApi &api, IAccountStore &store, std::string device);
    ~SignInService();
    SignInService(const SignInService &) = delete;
    SignInService &operator=(const SignInService &) = delete;

    // Reads the account kept on this computer (SignedIn when there is one) and starts the worker.
    void Start();
    SignInSnapshot Snapshot() const override;

    void BeginDiscord() override;                           // SignedOut -> Starting -> Waiting
    void ChooseGamertag(const std::string &name) override;  // Choosing -> Finishing
    void Cancel() override;                                 // back to SignedOut, from any sign-in step
    void SignOut() override;                                // the account goes (in every game)
    void Lost(const std::string &why) override;
    void Renamed(const std::string &name) override;

  private:
    void End(const std::string &why); // signed out: the account kept here goes; why, when given, is the error code
    enum class Job { None, Begin, Poll, Finish };

    void Run(std::stop_token stop);
    void DoBegin();
    void DoPoll();
    void DoFinish(const std::string &name);
    void Apply(const SignInProgress &progress);
    void Fail(const ApiStatus &status);
    void Changed(); // under lock
    void Schedule(Job job, Clock::duration after); // under lock

    IIdentityApi &api_;
    IAccountStore &store_;
    std::string device_;

    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    SignInSnapshot state_;
    std::string poll_token_, pending_name_;
    Job job_ = Job::None;
    Clock::time_point job_at_{};
    Clock::time_point expires_at_{};
    std::chrono::seconds interval_{2};
    uint64_t attempt_ = 0;  // a Cancel or a new sign-in makes older answers stale
    std::jthread worker_;
};

} // namespace infinity::core::identity
