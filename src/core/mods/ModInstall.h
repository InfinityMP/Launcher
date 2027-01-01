#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/Placeholders.h"
#include "core/mods/ModStore.h"
#include "core/system/Archive.h"
#include "core/system/Process.h"

namespace infinity::core::mods {

struct InstallOptions {
    std::string name;            // the mod's folder as the player or the site names it ("" from the archive)
    std::string variant;         // which of the archive's mods (one of InstallOutcome::variants); "" when it holds one
    bool replace = false;        // a mod in a folder of that name is replaced (else the outcome is "exists")
};

struct InstallOutcome {
    bool ok = false;
    std::string folder;          // where it went
    // "not-a-zip" (no archive Infinity reads), "encrypted", "volumes" (one part of a split archive), "damaged",
    // "not-a-mod", "unsafe", "too-big", "variants", "exists", "ours", "reserved" (a folder of the game's own), "refused" (a file
    // this game takes from no mod, in detail), "unpack", "importer", "cancelled"
    std::string error;
    std::string detail;
    std::vector<std::string> variants; // "variants": the mods the archive holds, to pick one of
};

// Puts a mod archive into the game's mods folder. Blocking: the mod job's thread calls it.
class IModInstaller {
  public:
    virtual ~IModInstaller() = default;
    using Progress = std::function<void(double fraction)>;
    virtual InstallOutcome Install(const std::filesystem::path &archive, const InstallOptions &options, const Progress &progress,
                                   const std::atomic<bool> &cancel) = 0;
    // The archives it takes, by extension ("zip").
    virtual std::vector<std::string> Formats() const = 0;
};

// The file's extension is one of formats (without letter case).
bool HasFormat(const std::string &file_name, const std::vector<std::string> &formats);

// The InstallOutcome error an archive that could not be read or unpacked gives ("unpack" for one that is fine but
// could not be written).
std::string ArchiveError(system::ArchiveFault fault);

// An archive (ZIP, RAR, 7z) unpacked into a folder of its own: the folder in it that is the mod (LookAtArchive),
// checked first (every entry and link stays inside the folder, no password, not past the size limits), unpacked
// beside the mods and moved into place once whole. Its marker folders spelled otherwise ("RomFS/") get the markers'
// spelling, which a recomp on Linux looks for. Never into Infinity's online mod's folder.
class ArchiveInstaller final : public IModInstaller {
  public:
    explicit ArchiveInstaller(ModStoreSpec spec) : spec_(std::move(spec)) {}
    InstallOutcome Install(const std::filesystem::path &archive, const InstallOptions &options, const Progress &progress,
                           const std::atomic<bool> &cancel) override;
    std::vector<std::string> Formats() const override { return system::ReadableArchiveFormats(); }

  private:
    ModStoreSpec spec_;
};

// The recomp's own tool (ModImporter), started with the archive and read line by line. With folder_args, a RAR or 7z
// is unpacked here first (checked as ArchiveInstaller checks it) and the tool given the folder.
class ImporterInstaller final : public IModInstaller {
  public:
    ImporterInstaller(games::ModImporter importer, games::Placeholders places, ModStoreSpec spec, system::IProcessLauncher &processes)
        : importer_(std::move(importer)), places_(std::move(places)), spec_(std::move(spec)), processes_(processes) {}
    InstallOutcome Install(const std::filesystem::path &archive, const InstallOptions &options, const Progress &progress,
                           const std::atomic<bool> &cancel) override;
    std::vector<std::string> Formats() const override;
    // The command it runs (no program: none of the candidates is there): given the archive, or the folder it was
    // unpacked into (folder_args).
    std::optional<system::ProcessSpec> Command(const std::filesystem::path &archive, const std::string &name, const std::string &variant,
                                               const std::filesystem::path &folder = {}) const;

  private:
    games::ModImporter importer_;
    games::Placeholders places_;
    ModStoreSpec spec_;
    system::IProcessLauncher &processes_;
};

// One line of a ModImporter ("done <folder> [key=value ...]", "error <code> <detail>"): applied to out. false for a
// line that is neither (the tool's other output).
bool ApplyImporterLine(const std::string &line, InstallOutcome &out);

// The name a mod's folder gets: the one given, else the archive's mod's own; cleaned (CleanFolderName).
std::string FolderNameFor(const InstallOptions &options, const std::string &root, const std::filesystem::path &archive);

// Infinity's online mod unpacked as <mods_dir>/<id>/, from an archive that holds <id>/ or is that folder itself. A copy
// there is replaced whole once the new one is unpacked, but for the files it keeps (KeptByMod): the "keep" of its
// mod.json, old and new, and `keep`. false with error set: the old copy is left as it was.
// `approved`: another author's (below).
struct ApprovedCopy {
    std::string record_name, record; // the launcher's own word of which file it is, in the new copy before it takes its place
    // The old copy's "keep" brings only files the new one does not have, and no program of it comes along at all. A copy that
    // was taken back waits in this folder ("": none was): it is left there, and its "keep" has no say.
    std::filesystem::path taken_back;
};
bool InstallModFolder(const std::filesystem::path &archive, const std::filesystem::path &mods_dir, const std::string &id,
                      std::vector<std::string> keep, const std::atomic<bool> &cancel, std::string *error,
                      const ApprovedCopy *approved = nullptr);

} // namespace infinity::core::mods
