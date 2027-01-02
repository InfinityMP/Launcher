#include "core/games/SetupPlanner.h"

#include "core/games/RecompSupport.h"

namespace infinity::core::games {

HostFacts CurrentHost(const system::SystemReport &report) {
    HostFacts host;
#if defined(_WIN32)
    host.platform = Platform::WindowsX64;
#elif defined(__aarch64__)
    host.platform = Platform::LinuxArm64;
#else
    host.platform = Platform::LinuxX64;
#endif
    host.avx2 = report.avx2;
    for (const system::RunnerInfo &r : report.runners)
        if (r.kind != system::RunnerInfo::Kind::Native) host.has_compat_runner = true;
    return host;
}

const ReleaseAsset *ChoosePackage(const InfinityProfile &profile, const HostFacts &host, Platform *platform) {
    const Package *pkg = profile.PackageFor(host.platform);
    if (!pkg && host.platform == Platform::LinuxX64) pkg = profile.PackageFor(Platform::WindowsX64);
    if (!pkg) return nullptr;
    if (platform) *platform = pkg->platform;
    for (const ReleaseAsset &a : pkg->assets)
        if (!a.needs_avx2 || host.avx2) return &a;
    return nullptr;
}

SetupPlan PlanSetup(const InstallFacts &facts, const HostFacts &host, bool fresh, const ReleaseAsset *chosen, const ReleaseAsset *chosen_mod) {
    SetupPlan plan;
    if (!facts.game) return plan;
    const InfinityProfile &profile = facts.game->infinity;
    if (profile.own) { // nothing of it is downloaded: it is there, or its own setup makes it, or it is not
        plan.platform = facts.windows_build ? Platform::WindowsX64 : host.platform;
        plan.needs_compat_runner = plan.platform == Platform::WindowsX64 && host.platform != Platform::WindowsX64;
        plan.build = facts.Manifest().prepare && !facts.set_up;
        plan.pick_files = facts.installed && !plan.build && facts.wants_files;
        plan.needs_copy = (plan.build || plan.pick_files) && !facts.Manifest().inputs.empty();
        if (!facts.installed && !plan.build) plan.blocker = "own-program";
        else if (plan.needs_compat_runner && !host.has_compat_runner) plan.blocker = "no-runner";
        return plan;
    }
    plan.package = nullptr;
    const ReleaseAsset *package = ChoosePackage(profile, host, &plan.platform);
    plan.needs_compat_runner = plan.platform == Platform::WindowsX64 && host.platform != Platform::WindowsX64;

    plan.swap = facts.needs_swap;
    if (fresh || facts.needs_swap) {
        if (!package && !chosen) {
            plan.blocker = "no-package";
            return plan;
        }
        plan.package = package;
    }
    // a setup that never finished, with a recomp older than the one Infinity supports: the supported release first (its
    // setup may take what the old one refused)
    if (!plan.package && !chosen && !facts.set_up && package && !facts.version.empty() && VersionNewer(profile.version, facts.version))
        plan.package = package, plan.update = true;
    if (chosen) plan.package = chosen, plan.update = true;
    if (plan.needs_compat_runner && !host.has_compat_runner) plan.blocker = "no-runner";

    const bool ours = !profile.mod || OwnMod(*profile.mod);
    plan.install_mod = (ours && (fresh || ModNeedsInstall(facts))) || (chosen_mod && profile.mod);
    if (chosen_mod && profile.mod) plan.mod = *chosen_mod;
    const bool mod_changes_code = plan.install_mod && profile.mod && profile.mod->needs_rebuild;
    // a swapped recomp builds again: the game it built belongs to the other recomp
    const bool builds = facts.game->manifest.prepare || facts.Manifest().prepare; // else there is nothing to run
    const bool keeps_copy = facts.Manifest().prepare && facts.Manifest().prepare->keeps_copy;
    const bool needed = fresh || facts.needs_swap || !facts.set_up || mod_changes_code || (chosen && profile.update_rebuilds);
    // after any update of the recomp or of its mod, a setup that needs no files of the player's runs too: it builds again what
    // the new files changed and ends at once when that is nothing. What an app says of its updates may be wrong (mkw-recomp's).
    const bool updated = keeps_copy && (chosen || (plan.install_mod && facts.mod_installed));
    plan.build = builds && (needed || updated);
    plan.check = plan.build && !needed;
    plan.needs_copy = plan.build && (fresh || !facts.set_up || !keeps_copy);
    return plan;
}

} // namespace infinity::core::games
