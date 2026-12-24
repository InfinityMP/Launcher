#pragma once

#include <string>

#include <yyjson.h>

// What an app's infinity.json may say, whatever game it is for (docs/infinity-manifest.md). Infinity's site holds a release to
// the same rules when it is entered, so that whoever approves it reads what the launcher does: tests/fixtures/manifests.json has
// the cases both are tried with.
namespace infinity::core::games {

// The rule it breaks, in words for its developer ("" none). Nothing else of a manifest is read before it was asked this.
std::string BrokenRule(yyjson_val *manifest);

// Whether it is nested no deeper than what the launcher takes: it is copied and walked one level inside another.
bool Shallow(yyjson_val *value);

} // namespace infinity::core::games
