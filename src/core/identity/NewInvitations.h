#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/identity/IdentityApi.h"

namespace infinity::core::identity {

// The invitations the player was not told of yet, by when the provider got each: one that is sent again is told again. Those
// nobody takes now are still new later, as long as they wait.
class NewInvitations {
  public:
    std::vector<Invitation> Take(const std::vector<Invitation> &waiting) {
        std::vector<Invitation> fresh;
        uint64_t latest = told_;
        for (const Invitation &inv : waiting) {
            if (inv.at > told_) fresh.push_back(inv);
            latest = std::max(latest, inv.at);
        }
        told_ = latest;
        return fresh; // the latest first, as they wait
    }

  private:
    uint64_t told_ = 0;
};

} // namespace infinity::core::identity
