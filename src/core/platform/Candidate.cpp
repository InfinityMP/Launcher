#include "core/platform/Candidate.h"

namespace infinity::core::platform {

namespace {
bool &Said() {
    static bool said = false;
    return said;
}
} // namespace

bool Candidate() { return Said(); }
void UseCandidate(bool candidate) { Said() = candidate; }

} // namespace infinity::core::platform
