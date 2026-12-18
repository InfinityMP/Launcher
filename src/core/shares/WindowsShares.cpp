// Windows' own network connections (WNet) and share listing (NetShareEnum): a share is then a UNC folder that
// std::filesystem reads as any other.
#include "core/shares/ShareClient.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <lm.h>
#include <winnetwk.h>

#include <system_error>

#include "core/platform/Paths.h"

#ifndef STYPE_MASK
#define STYPE_MASK 0x000000FF // lmshare.h's, not in every SDK
#endif
#ifndef ERROR_SMB_GUEST_LOGON_BLOCKED
#define ERROR_SMB_GUEST_LOGON_BLOCKED 1272L // "your organization's security policies block unauthenticated guest access"
#endif

namespace infinity::core::shares {

namespace fs = std::filesystem;

namespace {

std::wstring Wide(const std::string &s) { return platform::FromUtf8(s).wstring(); }
std::string Narrow(const std::wstring &s) { return platform::ToUtf8(fs::path(s)); }

std::string SystemWords(DWORD code) {
    wchar_t *text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    std::string out = text ? Narrow(text) : "error " + std::to_string(code);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == '.')) out.pop_back();
    return out;
}

ShareError ErrorOf(DWORD r, bool guest) {
    switch (r) {
    case NO_ERROR: return ShareError::None;
    case ERROR_ACCESS_DENIED:
    case ERROR_LOGON_FAILURE:
    case ERROR_INVALID_PASSWORD:
    case ERROR_BAD_USERNAME:
    case ERROR_ACCOUNT_RESTRICTION:
    case ERROR_ACCOUNT_DISABLED:
    case ERROR_PASSWORD_EXPIRED:
    case ERROR_ACCOUNT_LOCKED_OUT:
    case ERROR_LOGON_TYPE_NOT_GRANTED:
    case ERROR_NO_SUCH_LOGON_SESSION:
    case ERROR_NOT_AUTHENTICATED:
    case ERROR_SMB_GUEST_LOGON_BLOCKED: return guest ? ShareError::NeedsLogin : ShareError::WrongLogin;
    case ERROR_BAD_NET_NAME: return ShareError::NoShare;
    case ERROR_BAD_NETPATH:
    case ERROR_NO_NET_OR_BAD_PATH:
    case ERROR_NETWORK_UNREACHABLE:
    case ERROR_HOST_UNREACHABLE:
    case ERROR_NO_NETWORK:
    case ERROR_CONNECTION_REFUSED: return ShareError::Unreachable;
    case ERROR_SEM_TIMEOUT: return ShareError::TimedOut;
    default: return ShareError::Failed;
    }
}

bool Reachable(const std::string &unc) {
    std::error_code ec;
    return fs::is_directory(platform::FromUtf8(unc), ec);
}

DWORD Connect(const std::string &remote, const ShareLogin &login, bool as_guest_account) {
    const std::wstring wremote = Wide(remote);
    NETRESOURCEW nr{};
    nr.dwType = remote.ends_with("\\IPC$") ? RESOURCETYPE_ANY : RESOURCETYPE_DISK;
    nr.lpRemoteName = const_cast<wchar_t *>(wremote.c_str());
    if (as_guest_account) { // the server's guest account, as a NAS has it
        const std::wstring user = L"guest", password;
        return WNetAddConnection2W(&nr, password.c_str(), user.c_str(), CONNECT_TEMPORARY);
    }
    if (login.Guest()) return WNetAddConnection2W(&nr, nullptr, nullptr, CONNECT_TEMPORARY); // as the player is
    const std::wstring user = Wide(login.domain.empty() ? login.user : login.domain + "\\" + login.user), password = Wide(login.password);
    return WNetAddConnection2W(&nr, password.c_str(), user.c_str(), CONNECT_TEMPORARY);
}

// Connects, and once more after letting go of this session's other connection to the server (Windows takes one
// user per server: a guest connection made before stands in the way of a login).
DWORD ConnectOnce(const std::string &remote, const ShareLogin &login, bool as_guest_account) {
    DWORD r = Connect(remote, login, as_guest_account);
    if (r == ERROR_SESSION_CREDENTIAL_CONFLICT) {
        WNetCancelConnection2W(Wide(remote).c_str(), 0, FALSE);
        const size_t at = remote.find('\\', 2);
        if (at != std::string::npos) WNetCancelConnection2W(Wide(remote.substr(0, at) + "\\IPC$").c_str(), 0, FALSE);
        r = Connect(remote, login, as_guest_account);
    }
    return r == ERROR_ALREADY_ASSIGNED ? NO_ERROR : r;
}

class WindowsShares final : public IShareClient {
  public:
    std::string_view Name() const override { return "windows"; }

    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override {
        ShareOpened out;
        if (a.port > 0) {
            out.detail = "Windows reaches shares on port 445 only";
            return out;
        }
        const std::string root = a.share.empty() ? "\\\\" + a.server + "\\IPC$" : a.Root().Unc();
        const std::string folder = a.share.empty() ? "\\\\" + a.server : a.Unc();
        auto opened = [&]() -> ShareOpened {
            if (a.share.empty() || Reachable(folder)) return {ShareError::None, folder, false, ""};
            return {Reachable(a.Root().Unc()) ? ShareError::NoShare : login.Guest() ? ShareError::NeedsLogin : ShareError::WrongLogin, "", false, ""};
        };
        if (login.Guest() && !a.share.empty() && Reachable(folder)) return opened(); // open already
        DWORD r = ConnectOnce(root, login, false);
        if (r != NO_ERROR && login.Guest() && ErrorOf(r, true) == ShareError::NeedsLogin) r = ConnectOnce(root, login, true);
        if (r == NO_ERROR) return opened();
        out.error = ErrorOf(r, login.Guest());
        out.detail = SystemWords(r);
        return out;
    }

    ServerShares Shares(const ShareAddress &server, const ShareLogin &login) override {
        ServerShares out;
        if (!login.Guest()) {
            const DWORD r = ConnectOnce("\\\\" + server.server + "\\IPC$", login, false);
            if (r != NO_ERROR) {
                out.error = ErrorOf(r, false), out.detail = SystemWords(r);
                return out;
            }
        }
        SHARE_INFO_1 *shares = nullptr;
        DWORD read = 0, total = 0;
        const std::wstring name = Wide("\\\\" + server.server);
        const NET_API_STATUS r = NetShareEnum(const_cast<wchar_t *>(name.c_str()), 1, reinterpret_cast<LPBYTE *>(&shares), MAX_PREFERRED_LENGTH, &read, &total, nullptr);
        if (r != NERR_Success && r != ERROR_MORE_DATA) {
            out.error = ErrorOf(r, login.Guest()), out.detail = SystemWords(r);
            return out;
        }
        out.error = ShareError::None;
        for (DWORD i = 0; i < read; ++i)
            if ((shares[i].shi1_type & STYPE_MASK) == STYPE_DISKTREE && !(shares[i].shi1_type & STYPE_SPECIAL)) out.names.push_back(Narrow(shares[i].shi1_netname));
        NetApiBufferFree(shares);
        return out;
    }
};

} // namespace

std::unique_ptr<ShareChain> MakeSystemShares(IRemoteFiles **remote) {
    if (remote) *remote = nullptr;
    std::vector<std::unique_ptr<IShareClient>> clients;
    ShareSystem s;
    s.windows = true;
    for (const ClientKind k : ClientOrder(s))
        if (k == ClientKind::Windows) clients.push_back(std::make_unique<WindowsShares>());
    return std::make_unique<ShareChain>(std::move(clients));
}

std::vector<std::pair<ShareAddress, std::string>> OpenSystemShares() {
    std::vector<std::pair<ShareAddress, std::string>> out;
    HANDLE e = nullptr;
    if (WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, nullptr, &e) != NO_ERROR) return out;
    std::vector<unsigned char> buffer(64 * 1024);
    for (;;) {
        DWORD count = static_cast<DWORD>(-1), size = static_cast<DWORD>(buffer.size());
        if (WNetEnumResourceW(e, &count, buffer.data(), &size) != NO_ERROR) break;
        const auto *res = reinterpret_cast<const NETRESOURCEW *>(buffer.data());
        for (DWORD i = 0; i < count; ++i) {
            if (!res[i].lpRemoteName || (res[i].lpLocalName && *res[i].lpLocalName)) continue;
            if (const auto a = ParseShareAddress(Narrow(res[i].lpRemoteName)); a && !a->share.empty()) out.emplace_back(a->Root(), a->Root().Unc());
        }
    }
    WNetCloseEnum(e);
    return out;
}

} // namespace infinity::core::shares
