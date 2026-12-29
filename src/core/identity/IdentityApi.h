#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/identity/Saying.h"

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
    // what the Identity Provider holds of the consent to its privacy policy (known false: a provider that keeps none)
    bool privacy_known = false, privacy_accepted = false, privacy_enforced = false;
    std::string privacy_version;
};

// The Identity Provider's privacy policy: its text (Markdown) and the version a consent names (the text's SHA-256).
struct PrivacyPolicy {
    std::string text, version;
    bool enforced = false; // seats, friends and reports refused without the consent
};

// A player on the friends list (or a request), as the Identity Provider says.
struct FriendEntry {
    enum class State { Offline, Online, Playing };
    std::string name;
    State state = State::Offline;
    std::string game, game_name;  // Playing: the game's id and its name ("" when the server has none)
    std::string avatar_url;       // Discord's CDN only; "" none
    std::string place = {};       // Playing on the Infinity SDK, where the player can follow: PlaceAt's ("" nowhere)
    Saying detail = {};           // Playing: what they do there, as the game says
};

struct FriendList {
    std::vector<FriendEntry> friends, incoming, outgoing;
    std::string cursor;           // the next long poll's "since"
    std::string my_avatar_url;    // the signed-in player's own avatar (myAvatarUrl): Discord's CDN only; "" none
    bool invited = false;         // invitations wait for the player (Invitations says which)
};

// A friend's invitation to a game, waiting for the player there: the game takes it, and knows where it leads.
struct Invitation {
    std::string from, game, game_name; // the game's id and the provider's name for it ("" when it has none)
    uint64_t at = 0;                   // when it was sent, by the provider's clock
    Saying say = {};                   // what it is for, as the game says; nothing: a plain invitation
};

// A player's profile as the provider shows it to the signed-in player (its social part: no game numbers). Presence is
// shown only to the owner and their friends.
struct PlayerCard {
    std::string name, avatar_url;       // as registered; Discord's CDN only, "" none
    std::string relation;               // "owner", "friend", "member"
    int online = -1;                    // -1: not shown to this player; else 0 or 1
    bool playing = false;
    std::string game, game_name;        // playing: the game's id and the provider's name for it
    std::string friends_visibility;     // "everyone", "members", "me"
    bool friends_shown = false;         // the owner lets this player see the list
    std::vector<FriendEntry> friends;   // in the owner's own list, each one's state and game too
};

template <typename T> struct ApiResult {
    ApiStatus status;
    T value{};
};

// The Infinity Identity Provider (id.infinitymp.dev, /identity/v1). Blocking calls; any thread.
class IIdentityApi {
  public:
    virtual ~IIdentityApi() = default;
    // The provider's address, as accounts are kept under it.
    virtual const std::string &Origin() const = 0;

    virtual ApiResult<DiscordSignIn> BeginDiscordSignIn(const std::string &device) = 0;
    virtual ApiResult<SignInProgress> PollDiscordSignIn(const std::string &poll_token) = 0;
    virtual ApiResult<SignInProgress> FinishDiscordSignIn(const std::string &poll_token, const std::string &gamertag) = 0;

    // Signs the account in (marks it online for friends) and returns its presence token. quiet: a session with everything but
    // that, for a launcher without its window; a provider that knows none makes a usual one.
    virtual ApiResult<Presence> StartPresence(const std::string &name, const std::string &secret, bool quiet) = 0;
    virtual ApiStatus EndPresence(const std::string &token) = 0;
    virtual ApiResult<PrivacyPolicy> Privacy() = 0;
    // The consent to the policy of that version (409 PRIVACY_VERSION: it changed since; read it again).
    virtual ApiStatus AcceptPrivacy(const std::string &presence_token, const std::string &version) = 0;
    // A short-lived (about 10 minutes) signed token saying who the player is, for the service at aud (its origin).
    virtual ApiResult<std::string> IdentityToken(const std::string &presence_token, const std::string &aud) = 0;

    // Keys that only play: the ids of those the account has, and one more, for every game on this computer. 404 from a
    // provider that makes none.
    virtual ApiResult<std::vector<std::string>> PlayKeys(const std::string &presence_token) = 0;
    virtual ApiResult<std::string> MakePlayKey(const std::string &presence_token) = 0;

    // The friends and requests. since "": at once; a cursor: when they change, or after about 25 s (up to 35 s).
    virtual ApiResult<FriendList> Friends(const std::string &token, const std::string &since) = 0;
    enum class FriendAction { Request, Accept, Remove }; // Remove: reject, cancel or end
    // The invitations waiting, the latest first. They stay there for their games.
    virtual ApiResult<std::vector<Invitation>> Invitations(const std::string &token) = 0;
    virtual ApiStatus ActOnFriend(const std::string &token, FriendAction action, const std::string &name) = 0;
    // GET /players/{name} ("": the signed-in player's own). 404 PROFILE_NOT_FOUND, 401 PRESENCE_NOT_FOUND, 429.
    virtual ApiResult<PlayerCard> Player(const std::string &token, const std::string &name) = 0;
    // PUT /players/me/friends-visibility: who sees the player's friends list ("everyone", "members", "me").
    virtual ApiStatus SetFriendsVisibility(const std::string &token, const std::string &visibility) = 0;
};

} // namespace infinity::core::identity
