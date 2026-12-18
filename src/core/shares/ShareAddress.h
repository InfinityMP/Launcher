#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace infinity::core::shares {

// Where a network share (SMB) is: its server (a name or an IP address), the share, the folders under it ('/' between
// them), and who connects to it (a domain or workgroup, a user; neither for a guest). Never a password.
struct ShareAddress {
    std::string server, share, folder;
    std::string domain, user;
    int port = 0; // 0: SMB's own (445)

    // smb://server[:port]/share/folder, escaped as a URL; "domain;user@" before the server when with_user
    std::string Url(bool with_user = false) const;
    // \\server\share\folder (a UNC path has no port)
    std::string Unc() const;
    // server[:port] as a connection takes it (an IPv6 address between [ ])
    std::string Host() const;
    // The share alone, without its folder.
    ShareAddress Root() const;
    // The same share: server, port and share, letter case aside (folder and user aside).
    bool SameShare(const ShareAddress &o) const;
    // What the share is known by: "server:port/share", in lower case.
    std::string Key() const;
};

// Who connects to a share. A guest has no user.
struct ShareLogin {
    std::string domain, user, password;
    bool Guest() const { return user.empty(); }
};

// An address as players paste it: "\\server\share\folder", "//server/share", "smb://[domain;]user[:password]@server[:port]/share/folder"
// (escaped as a URL), a server alone ("\\nas", "smb://nas"). bare: a server's name or IP address without any of those
// prefixes is taken too ("nas", "nas/games/mkw", "192.168.1.20:4450", "me@nas/games"). The password a URL carries
// goes to *password, never into the address.
std::optional<ShareAddress> ParseShareAddress(std::string_view text, std::string *password = nullptr, bool bare = false);

// A name or an IP address a server can have: letters, digits, '-', '_', '.', an IPv6 address.
bool ValidServer(std::string_view server);

// %XX for what a URL's part cannot hold as it is; keep_slash: '/' stays (a path).
std::string UrlEscape(std::string_view s, bool keep_slash);
std::string UrlUnescape(std::string_view s);

// The fields of the form that connects to a share, as the player fills them in.
struct ShareForm {
    std::string server, share, folder, domain, user, password, port;
    bool auth = false;    // a user name and password; off: as a guest
    bool remember = true; // kept for next time (the password in the system's store, or for the session)
};

enum class FormProblem : unsigned char { None, NoServer, BadServer, BadPort, NoUser, BadShare };

// What stops the form from connecting, if anything.
FormProblem CheckForm(const ShareForm &f);
// A whole address typed or pasted in the server's field, spread over the fields: its share, folder, port, user and
// password (which switch the login on). false when the field holds a server alone (or nothing it can read).
bool SpreadAddress(ShareForm &f);
// The form's share and login (CheckForm said None).
ShareAddress FormAddress(const ShareForm &f);
ShareLogin FormLogin(const ShareForm &f);
// The form for a known share (its password is not in it).
ShareForm FormFor(const ShareAddress &a);

} // namespace infinity::core::shares
