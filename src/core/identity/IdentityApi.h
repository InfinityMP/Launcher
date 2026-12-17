#pragma once

#include <string>

namespace infinity::core::identity {

// How a call to the Identity Provider ended. status 0: no answer (offline, DNS, TLS, timeout).
struct ApiStatus {
    int status = 0;
    int retry_after = 0;  // seconds, from a 429
    std::string code;     // the server's error code (CANCELLED, NAME_REGISTERED, DISCORD_REQUIRED, ...)
    std::string message;  // the server's words for the player
    bool Ok() const { return status >= 200 && status < 300; }
    bool Offline() const { return status == 0; }
};

// A Discord sign-in just begun: the code to show, the page to open, and what polls it.
struct DiscordSignIn {
    std::string code;        // "K7Q2-M9XD"
    std::string url;         // the page (also the QR code's content)
    std::string poll_token;
    int expires_in = 600;    // seconds
    int interval = 2;        // seconds between polls
};

// Where a Discord sign-in is.
struct SignInProgress {
    enum class State { Waiting, Confirming, Choose, Done, Failed };
    State state = State::Waiting;
    // Choose: a Discord account without a gamertag yet
    std::string suggested, discord_name;
    std::string avatar_url;  // Choose, Done: Discord's CDN only
    // Done
    std::string name;
    std::string secret;      // the device key (or the PIN of a gamertag made now): what signs this device in
    bool created = false;
    // Failed
    std::string code, message;
    std::string gamertag;    // Failed with DISCORD_HAS_GAMERTAG
};

// A signed-in session: the presence token that the friends and token routes take.
struct Presence {
    std::string token;
    std::string name;        // as the server spells it
};

template <typename T> struct ApiResult {
    ApiStatus status;
    T value{};
};

// The Infinity Identity Provider (id.anarqz.dev, /identity/v1). Blocking calls; any thread.
class IIdentityApi {
  public:
    virtual ~IIdentityApi() = default;
    // The provider's address, as accounts are kept under it.
    virtual const std::string &Origin() const = 0;

    virtual ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &device) = 0;
    virtual ApiResult<SignInProgress> PollDiscordSignIn(const std::string &poll_token) = 0;
    virtual ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &poll_token, const std::string &gamertag) = 0;

    // Signs the account in (marks it online for friends) and returns its presence token.
    virtual ApiResult<Presence> StartPresence(const std::string &name, const std::string &secret) = 0;
    virtual ApiStatus EndPresence(const std::string &token) = 0;
};

} // namespace infinity::core::identity
