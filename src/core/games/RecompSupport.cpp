#include "core/games/RecompSupport.h"


#include "core/games/GameCatalog.h"

namespace infinity::core::games {
namespace {

std::string Replace(std::string text, const std::string &from, const std::string &to) {
    if (from.empty()) return text;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
    return text;
}

bool Pinned(const InfinityProfile &profile, auto &&same) {
    for (const Package &p : profile.packages)
        for (const ReleaseAsset &a : p.assets)
            if (same(a)) return true;
    return false;
}

} // namespace

// Infinity's organisation on GitHub: what installs of before 2026-12 say of the recomps that have moved to their author since.
bool OwnRepo(std::string_view repo) { return SameOwner(repo, "InfinityMP/Launcher"); }

bool SameOwner(std::string_view a, std::string_view b) {
    const auto owner = [](std::string_view repo) { // of owner/name, whole
        const size_t end = repo.find('/');
        return end == std::string_view::npos || end + 1 == repo.size() ? std::string_view() : repo.substr(0, end);
    };
    return !owner(a).empty() && SameRepo(owner(a), owner(b));
}

bool OwnRecomp(const InstallFacts &facts) {
    if (!facts.game) return false;
    const InfinityProfile &profile = facts.game->infinity;
    if (!profile.app.empty() || profile.fixed) return false; // each version of it is approved, whosever it is
    const std::string repo = facts.repo.empty() ? RecompRepo(profile) : facts.repo;
    return OwnRepo(repo) || (profile.fork && SameRepo(repo, RecompRepo(profile)));
}

bool OwnMod(const ModSpec &mod) { return mod.app.empty() && OwnRepo(mod.asset.repo); }

RecompSupport SupportOf(const InstallFacts &facts, const LibraryEntry &entry) {
    if (!facts.game) return RecompSupport::Untold;
    if (OwnRecomp(facts)) return RecompSupport::Supported; // every release of Infinity's own
    const InfinityProfile &profile = facts.game->infinity;
    // installed by the launcher: what it unpacked, by its SHA-256 (or, from before that was kept, its name)
    if (!entry.package_sha256.empty())
        return Pinned(profile, [&](const ReleaseAsset &a) { return a.sha256 == entry.package_sha256; }) ? RecompSupport::Supported
                                                                                                        : RecompSupport::Unknown;
    if (!entry.package.empty())
        return Pinned(profile, [&](const ReleaseAsset &a) { return a.name == entry.package; }) ? RecompSupport::Supported
                                                                                              : RecompSupport::Unknown;
    // a folder of the player's: its version file
    if (facts.version.empty() || profile.version.empty()) return RecompSupport::Untold;
    return update::CompareVersions(facts.version, profile.version) == 0 ? RecompSupport::Supported : RecompSupport::Unknown;
}

std::string RecompRepo(const InfinityProfile &profile) {
    for (const Package &p : profile.packages)
        for (const ReleaseAsset &a : p.assets)
            if (!a.repo.empty()) return a.repo;
    return profile.repo;
}

std::optional<ReleaseAsset> UpdateAsset(const InfinityProfile &profile, const HostFacts &host, const update::Release &release) {
    Platform platform = host.platform;
    const ReleaseAsset *pinned = ChoosePackage(profile, host, &platform);
    if (!pinned || profile.version.empty() || release.version.empty()) return std::nullopt;
    if (pinned->name.find(profile.version) == std::string::npos) return std::nullopt; // its name does not carry the version
    const std::string name = Replace(pinned->name, profile.version, release.version);
    for (const update::ReleaseAsset &a : release.assets) {
        if (a.name != name) continue;
        if (a.sha256.empty()) return std::nullopt;
        ReleaseAsset out = *pinned;
        out.tag = release.tag;
        out.name = a.name;
        out.size = a.size;
        out.sha256 = a.sha256;
        out.strip = Replace(pinned->strip, profile.version, release.version);
        return out;
    }
    return std::nullopt;
}


std::string RecordedVersion(const LibraryEntry &entry, const InfinityProfile &profile) {
    if (!entry.package_version.empty()) return entry.package_version;
    const bool pinned = !entry.package_sha256.empty() ? Pinned(profile, [&](const ReleaseAsset &a) { return a.sha256 == entry.package_sha256; })
                        : !entry.package.empty()      ? Pinned(profile, [&](const ReleaseAsset &a) { return a.name == entry.package; })
                                                      : false;
    return pinned ? profile.version : std::string();
}

std::optional<ReleaseAsset> ModUpdateAsset(const ModSpec &mod, const update::Release &release) {
    if (!OwnMod(mod) || mod.version.empty() || release.version.empty() || mod.asset.name.find(mod.version) == std::string::npos) return std::nullopt;
    const std::string name = Replace(mod.asset.name, mod.version, release.version);
    for (const update::ReleaseAsset &a : release.assets) {
        if (a.name != name) continue;
        if (a.sha256.empty()) return std::nullopt;
        ReleaseAsset out = mod.asset;
        out.tag = release.tag, out.name = a.name, out.size = a.size, out.sha256 = a.sha256;
        out.strip = Replace(mod.asset.strip, mod.version, release.version);
        return out;
    }
    return std::nullopt;
}

std::optional<ReleaseAsset> AutoUpdate(const InstallFacts &facts, const LibraryEntry &entry, const HostFacts &host, const update::Release &latest) {
    if (!facts.game || entry.held || !OwnRecomp(facts) || latest.prerelease || !IsNewer(latest, facts)) return std::nullopt;
    return UpdateAsset(facts.game->infinity, host, latest);
}

std::optional<ReleaseAsset> AutoModUpdate(const InstallFacts &facts, const update::Release &latest) {
    if (!facts.game || !facts.game->infinity.mod || facts.mod_held || latest.prerelease) return std::nullopt;
    const ModSpec &mod = *facts.game->infinity.mod;
    const std::string &have = facts.mod_installed && !facts.mod_version.empty() ? facts.mod_version : mod.version;
    if (have.empty() || update::CompareVersions(latest.version, have) <= 0) return std::nullopt;
    return ModUpdateAsset(mod, latest);
}

bool Holds(const std::string &chosen, const std::optional<update::Release> &latest) {
    return !latest || update::CompareVersions(chosen, latest->version) < 0;
}

bool IsNewer(const update::Release &latest, const InstallFacts &facts) {
    if (!facts.game || latest.version.empty()) return false;
    const std::string &have = facts.version.empty() ? facts.game->infinity.version : facts.version;
    return !have.empty() && update::CompareVersions(latest.version, have) > 0;
}

} // namespace infinity::core::games
