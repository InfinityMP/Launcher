#include "core/identity/FriendsAnswer.h"

#include <algorithm>
#include <cctype>

#include "core/games/JsonRead.h"
#include "core/online/Untrusted.h"

namespace infinity::core::identity {

namespace json = core::games::json;

namespace {

constexpr size_t kMaxFriends = 100, kMaxRequests = 50, kMaxGame = 24, kMaxGameName = 48, kMaxPicture = 143, kMaxCursor = 63, kMaxInvitations = 16;

bool Every(const std::string &s, bool (*fits)(char)) { return std::all_of(s.begin(), s.end(), fits); }
bool Alnum(char ch) {
    const auto c = static_cast<unsigned char>(ch);
    return c < 0x80 && std::isalnum(c);
}

bool NameOk(const std::string &name) {
    return name.size() >= 3 && name.size() <= 16 && Every(name, [](char c) { return Alnum(c) || c == '-' || c == '_'; });
}

std::string Game(const std::string &id) {
    const bool ok = id.size() <= kMaxGame && Every(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
    return ok ? id : "";
}

// {"key": "raid", "params": {"members": 2}}: whole or not at all.
Saying Said(yyjson_val *v) {
    constexpr size_t kMaxName = 24, kMaxParams = 4;
    constexpr uint64_t kMaxNumber = 9999;
    const auto name_ok = [](const std::string &s) {
        return !s.empty() && s.size() <= kMaxName && Every(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
    };
    Saying out;
    out.key = json::Str(v, "key");
    if (!name_ok(out.key)) return {};
    yyjson_val *params = json::Get(v, "params"), *key, *number;
    if (params && (!yyjson_is_obj(params) || yyjson_obj_size(params) > kMaxParams)) return {};
    size_t i, n;
    yyjson_obj_foreach(params, i, n, key, number) {
        const std::string name = json::Str(key);
        if (!name_ok(name) || name == "player" || !yyjson_is_uint(number) || yyjson_get_uint(number) > kMaxNumber) return {};
        out.params[name] = static_cast<uint32_t>(yyjson_get_uint(number));
    }
    return out;
}

// Discord's CDN only: a server cannot make the launcher load anything else.
std::string Picture(const std::string &url) {
    const auto plain = [](char c) { return Alnum(c) || std::string_view("/:._-?=&").find(c) != std::string_view::npos; };
    const bool ok = url.starts_with("https://cdn.discordapp.com/") && url.size() <= kMaxPicture && url.find("..") == std::string::npos && Every(url, plain);
    return ok ? url : "";
}

std::vector<FriendEntry> People(yyjson_val *list, size_t most, bool friends) {
    std::vector<FriendEntry> out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(list, i, n, v) {
        if (out.size() == most) break;
        FriendEntry e;
        e.name = json::Str(v, "name");
        if (!NameOk(e.name)) continue;
        if (friends) {
            const std::string state = json::Str(v, "state");
            e.state = state == "playing" ? FriendEntry::State::Playing : state == "online" ? FriendEntry::State::Online : FriendEntry::State::Offline;
            e.game = Game(json::Str(v, "game"));
            if (!e.game.empty()) e.game_name = online::CleanText(json::Str(v, "gameName"), kMaxGameName);
            if (!e.game.empty() && e.state == FriendEntry::State::Playing) e.detail = Said(json::Get(v, "detail"));
            e.avatar_url = Picture(json::Str(v, "avatarUrl"));
            if (!e.game.empty() && json::Bool(v, "joinable")) e.place = online::PlaceAt(json::Str(v, "server"));
        }
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace

std::optional<FriendList> ParseFriends(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_arr(json::Get(root, "friends"))) return std::nullopt;
    FriendList out;
    out.friends = People(json::Get(root, "friends"), kMaxFriends, true);
    out.incoming = People(json::Get(root, "incoming"), kMaxRequests, false);
    out.outgoing = People(json::Get(root, "outgoing"), kMaxRequests, false);
    out.my_avatar_url = Picture(json::Str(root, "myAvatarUrl"));
    out.invited = yyjson_is_uint(json::Get(root, "invited"));
    yyjson_val *cursor = json::Get(root, "cursor");
    out.cursor = yyjson_is_uint(cursor) ? std::to_string(yyjson_get_uint(cursor)) : json::Str(cursor);
    // it goes into an address: only what a cursor can hold
    if (out.cursor.size() > kMaxCursor || !Every(out.cursor, [](char c) { return Alnum(c) || c == '-' || c == '_' || c == '.'; })) out.cursor.clear();
    return out;
}

std::vector<Invitation> ParseInvitations(std::string_view text) {
    const json::Doc doc(text);
    std::vector<Invitation> out;
    size_t i, n;
    yyjson_val *v;
    yyjson_arr_foreach(json::Get(doc.Root(), "invites"), i, n, v) {
        if (out.size() == kMaxInvitations) break;
        Invitation one;
        one.from = json::Str(v, "from"), one.game = Game(json::Str(v, "game"));
        if (!NameOk(one.from) || one.game.empty()) continue;
        one.game_name = online::CleanText(json::Str(v, "gameName"), kMaxGameName);
        one.at = yyjson_get_uint(json::Get(v, "at"));
        one.say = Said(json::Get(v, "say"));
        out.push_back(std::move(one));
    }
    return out;
}

} // namespace infinity::core::identity
