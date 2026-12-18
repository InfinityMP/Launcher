#include "core/shares/ShareClient.h"

namespace infinity::core::shares {

namespace {

int Rank(ShareError e) {
    switch (e) {
    case ShareError::None: return 9;
    case ShareError::WrongLogin: return 8;
    case ShareError::NeedsLogin: return 7;
    case ShareError::NoShare: return 6;
    case ShareError::Unreachable: return 5;
    case ShareError::TimedOut: return 4;
    case ShareError::Failed: return 3;
    case ShareError::Unavailable: return 1;
    }
    return 0;
}

} // namespace

std::vector<ClientKind> ClientOrder(const ShareSystem &s) {
    if (s.windows) return {ClientKind::Windows};
    std::vector<ClientKind> out{ClientKind::Mounted};
    if (s.kio_fuse) out.push_back(ClientKind::KioFuse);
    if (s.gvfs_smb) out.push_back(ClientKind::Gvfs);
    if (s.userspace) out.push_back(ClientKind::Userspace);
    return out;
}

bool StopsChain(ShareError e) { return e == ShareError::None || e == ShareError::Unreachable || e == ShareError::TimedOut; }

ShareError MoreTelling(ShareError a, ShareError b) { return Rank(b) > Rank(a) ? b : a; }

ShareOpened ShareChain::Open(const ShareAddress &a, const ShareLogin &login) {
    ShareOpened worst;
    worst.error = ShareError::Unavailable;
    for (const auto &c : clients_) {
        ShareOpened r = c->Open(a, login);
        if (StopsChain(r.error)) return r;
        if (MoreTelling(worst.error, r.error) != worst.error || (worst.detail.empty() && r.error == worst.error)) worst = std::move(r);
    }
    return worst;
}

ServerShares ShareChain::Shares(const ShareAddress &server, const ShareLogin &login) {
    ServerShares worst;
    for (const auto &c : clients_) {
        ServerShares r = c->Shares(server, login);
        if (StopsChain(r.error)) return r;
        if (MoreTelling(worst.error, r.error) != worst.error) worst = std::move(r);
    }
    return worst;
}

} // namespace infinity::core::shares
