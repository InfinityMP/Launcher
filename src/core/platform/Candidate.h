#pragma once

namespace infinity::core::platform {

// This launcher is a release candidate (its version says so: "0.2.0-rc.1"). It runs beside the finished launcher and shares
// nothing with it: it talks to the network the next version is tried on (online/Endpoints.h), and its data, its sign-in and
// the games it installs have folders of their own. The finished version it becomes goes on where the last finished one was.
// main says it once, before anything asks.
bool Candidate();
void UseCandidate(bool candidate);

} // namespace infinity::core::platform
