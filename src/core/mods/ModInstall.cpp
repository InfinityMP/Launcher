#include "core/mods/ModInstall.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <system_error>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/mods/ModArchive.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"

namespace infinity::core::mods {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

InstallOutcome Failed(std::string error, std::string detail = {}) {
    InstallOutcome out;
    out.error = std::move(error);
    out.detail = std::move(detail);
    return out;
}

bool IsOurs(const ModStoreSpec &spec, const std::string &name) { return !spec.ours_id.empty() && Lower(name) == Lower(spec.ours_id); }

// An ini key's value, its letter case aside ("" when the file or the key is not there).
std::string IniValueAnyCase(const fs::path &file, const std::string &key) {
    std::ifstream in(file, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        auto trim = [](std::string &s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
        };
        trim(k), trim(v);
        if (k.empty() || k.front() == '#' || k.front() == ';' || Lower(k) != Lower(key)) continue;
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        return v;
    }
    return {};
}

// The mod's top-level files and folders named like a marker but for letter case ("RomFS", "Plugin") take the
// marker's spelling: Windows finds them either way, a recomp on Linux only so.
void SpellMarkers(const fs::path &mod, const std::vector<std::string> &markers) {
    std::error_code ec;
    std::vector<fs::path> names;
    for (auto it = fs::directory_iterator(mod, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) names.push_back(it->path().filename());
    for (const fs::path &name : names) {
        const std::string have = platform::ToUtf8(name);
        for (const std::string &marker : markers) {
            if (have == marker || Lower(have) != Lower(marker)) continue;
            if (std::any_of(names.begin(), names.end(), [&](const fs::path &n) { return platform::ToUtf8(n) == marker; })) break;
            // through a name of its own: on Windows "RomFS" -> "romfs" is the same name
            const fs::path aside = mod / platform::FromUtf8(".infinity-case-" + marker);
            std::error_code move_ec;
            fs::rename(mod / name, aside, move_ec);
            if (!move_ec) fs::rename(aside, mod / platform::FromUtf8(marker), move_ec);
            if (move_ec) log::Warning("mods: {} could not be renamed {}: {}", have, marker, move_ec.message());
            break;
        }
    }
}

// A mod.json's "keep" (none when there is no such file).
std::vector<std::string> KeepOf(const fs::path &mod_json) {
    std::ifstream in(mod_json, std::ios::binary);
    if (!in) return {};
    std::ostringstream text;
    text << in.rdbuf();
    const games::json::Doc doc(text.str());
    return games::json::Strings(doc.Root(), "keep");
}

// A file the system or a mod loader runs, by its name.
bool IsProgram(const fs::path &file) {
    const std::string name = Lower(platform::ToUtf8(file.filename()));
    if (name.find(".so.") != std::string::npos) return true;
    for (const char *end : {".dll", ".exe", ".so", ".dylib", ".asi", ".sys", ".com", ".bat", ".cmd", ".ps1", ".sh"})
        if (name.ends_with(end)) return true;
    return false;
}

} // namespace

std::string ArchiveError(system::ArchiveFault fault) {
    using F = system::ArchiveFault;
    switch (fault) {
    case F::NotArchive: return "not-a-zip";
    case F::Encrypted: return "encrypted";
    case F::MultiVolume: return "volumes";
    case F::Damaged: return "damaged";
    case F::Unsafe: return "unsafe";
    case F::Cancelled: return "cancelled";
    case F::None:
    case F::Disk: break;
    }
    return "unpack";
}

bool HasFormat(const std::string &file_name, const std::vector<std::string> &formats) {
    const size_t dot = file_name.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string ext = Lower(file_name.substr(dot + 1));
    return std::any_of(formats.begin(), formats.end(), [&](const std::string &f) { return Lower(f) == ext; });
}

std::string FolderNameFor(const InstallOptions &options, const std::string &root, const fs::path &archive) {
    return CleanFolderName(options.name.empty() ? RootName(root, archive) : options.name);
}

bool InstallModFolder(const fs::path &archive, const fs::path &mods_dir, const std::string &id, std::vector<std::string> keep,
                      const std::atomic<bool> &cancel, std::string *error, const ApprovedCopy *approved) {
    const fs::path target = mods_dir / platform::FromUtf8(id);
    const fs::path staging = mods_dir / platform::FromUtf8(".infinity-new-" + id);
    const fs::path aside = mods_dir / platform::FromUtf8(".infinity-old-" + id);
    auto fail = [&](const std::string &why) {
        std::error_code ignored;
        fs::remove_all(staging, ignored);
        if (error) *error = why;
        return false;
    };
    std::error_code ec;
    // an earlier try that was cut off between its two moves left the player's copy aside
    if (!fs::exists(target, ec) && fs::is_directory(aside, ec)) fs::rename(aside, target, ec);
    std::string list_error;
    const auto entries = system::ListArchive(archive, &list_error);
    if (!entries) return fail(list_error);
    // the archive holds <id>/ (every entry is in it), or is the mod's folder itself
    const std::string top = id + "/";
    const bool foldered = !entries->empty() && std::all_of(entries->begin(), entries->end(), [&](const system::ArchiveEntry &e) {
        return e.name.starts_with(top);
    });
    fs::remove_all(staging, ec);
    const auto r = system::ExtractArchive(archive, staging, foldered ? top : "", {}, cancel);
    if (!r.ok) return fail(r.error);

    // the old copy's files the mod keeps (the player's settings, logs) go into the new one
    for (std::string &pattern : KeepOf(staging / "mod.json")) keep.push_back(std::move(pattern));
    const bool taken_back = approved && !approved->taken_back.empty();
    const fs::path old = taken_back ? approved->taken_back : target;
    std::vector<std::string> old_keep = taken_back ? std::vector<std::string>() : KeepOf(old / "mod.json");
    if (!approved) std::move(old_keep.begin(), old_keep.end(), std::back_inserter(keep)), old_keep.clear();
    for (auto it = fs::recursive_directory_iterator(old, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code file_ec;
        if (!it->is_regular_file(file_ec)) continue;
        const fs::path rel = it->path().lexically_relative(old);
        if (approved && IsProgram(rel)) continue;
        if (!KeptByMod(keep, platform::ToUtf8(rel)) && (!KeptByMod(old_keep, platform::ToUtf8(rel)) || fs::exists(staging / rel, file_ec))) continue;
        fs::create_directories((staging / rel).parent_path(), file_ec);
        fs::copy_file(it->path(), staging / rel, fs::copy_options::overwrite_existing, file_ec);
        if (file_ec) return fail("cannot keep " + platform::ToUtf8(rel) + ": " + file_ec.message());
    }

    if (approved) { // last: nothing of the archive or the old copy speaks for the launcher
        std::ofstream out(staging / platform::FromUtf8(approved->record_name), std::ios::binary | std::ios::trunc);
        out << approved->record;
        out.close();
        if (out.fail()) return fail("cannot write " + approved->record_name);
    }

    // the old copy waits aside until the new one is in place (a file of it in use: nothing changes)
    fs::remove_all(aside, ec);
    const bool had = fs::exists(target, ec);
    if (had) {
        fs::rename(target, aside, ec);
        if (ec) return fail("the old " + id + " cannot be moved (the game running?): " + ec.message());
    }
    fs::rename(staging, target, ec);
    if (ec) {
        std::error_code back;
        if (had) fs::rename(aside, target, back);
        return fail("cannot move it into " + platform::ToUtf8(target) + ": " + ec.message());
    }
    fs::remove_all(aside, ec);
    return true;
}

InstallOutcome ArchiveInstaller::Install(const fs::path &archive, const InstallOptions &options, const Progress &progress,
                                         const std::atomic<bool> &cancel) {
    std::string error;
    system::ArchiveFault fault = system::ArchiveFault::None;
    const auto entries = system::ListArchive(archive, &error, &fault);
    if (!entries) return Failed(ArchiveError(fault), error);
    const ArchiveLook look = LookAtArchive(*entries, spec_.markers);
    if (!look.unsafe.empty()) return Failed("unsafe", look.unsafe);
    if (!look.locked.empty()) return Failed("encrypted", look.locked);
    if (look.TooBig()) return Failed("too-big", std::to_string(look.files) + " files, " + std::to_string(look.bytes >> 20) + " MB");
    // anywhere in it: a part without the file that the others need would do nothing
    for (const system::ArchiveEntry &e : *entries)
        if (!e.folder && KeptByMod(spec_.refused, e.name)) return Failed("refused", e.name);
    if (look.roots.empty()) return Failed("not-a-mod");
    std::string root = look.roots.front();
    if (!options.variant.empty()) {
        if (std::find(look.roots.begin(), look.roots.end(), options.variant) == look.roots.end()) return Failed("not-a-mod", options.variant);
        root = options.variant;
    } else if (look.roots.size() > 1) {
        InstallOutcome out = Failed("variants");
        out.variants = look.roots;
        return out;
    }
    const std::string name = FolderNameFor(options, root, archive);
    if (name.empty()) return Failed("not-a-mod", "no name");
    if (IsOurs(spec_, name)) return Failed("ours", name);
    if (spec_.Hides(name)) return Failed("reserved", name);
    const fs::path target = spec_.mods_dir / platform::FromUtf8(name);
    std::error_code ec;
    if (fs::exists(target, ec) && !options.replace) {
        InstallOutcome out = Failed("exists", name);
        out.folder = name;
        return out;
    }

    // unpacked beside the mods first (a dot folder: no recomp reads it), moved into place once whole
    const fs::path staging = spec_.mods_dir / platform::FromUtf8(".infinity-new-" + name);
    fs::remove_all(staging, ec);
    uint64_t bytes = 0; // what of the archive is this mod's
    for (const system::ArchiveEntry &e : *entries)
        if (!e.folder && e.name.starts_with(root)) bytes += e.size;
    const double total = bytes ? static_cast<double>(bytes) : 1.0;
    const auto r = system::ExtractArchive(archive, staging, root, [&](uint64_t bytes) {
        if (progress) progress(std::min(1.0, static_cast<double>(bytes) / total));
    }, cancel);
    if (!r.ok) {
        fs::remove_all(staging, ec);
        return Failed(cancel.load() ? "cancelled" : ArchiveError(r.fault), r.error);
    }
    SpellMarkers(staging, spec_.markers);
    fs::remove_all(target, ec);
    fs::rename(staging, target, ec);
    if (ec) {
        fs::remove_all(staging, ec);
        return Failed("unpack", "cannot move it into " + platform::ToUtf8(target));
    }
    if (progress) progress(1);
    log::Info("mods: {} installed in {} ({} files)", platform::ToUtf8(archive.filename()), platform::ToUtf8(target), r.files);
    InstallOutcome out;
    out.ok = true;
    out.folder = name;
    return out;
}

bool ApplyImporterLine(const std::string &line, InstallOutcome &out) {
    if (line.starts_with("done ")) {
        std::string name = line.substr(5);
        // the name may hold spaces: what follows it is " key=value" (a name never holds '=')
        for (size_t at = name.find(' '); at != std::string::npos; at = name.find(' ', at + 1)) {
            const size_t eq = name.find('=', at), next = name.find(' ', at + 1);
            if (eq != std::string::npos && (next == std::string::npos || eq < next)) {
                name.resize(at);
                break;
            }
        }
        out.ok = !name.empty();
        out.folder = name;
        out.error.clear();
        return true;
    }
    if (line.starts_with("error ")) {
        const std::string rest = line.substr(6);
        const size_t sp = rest.find(' ');
        const std::string code = rest.substr(0, sp), detail = sp == std::string::npos ? std::string() : rest.substr(sp + 1);
        out.ok = false;
        out.detail = detail;
        if (code == "variants") {
            out.error = "variants";
            out.variants.clear();
            std::istringstream in(detail);
            for (std::string v; std::getline(in, v, '\t');)
                if (!v.empty()) out.variants.push_back(v);
        } else if (code == "layout") {
            out.error = "not-a-mod";
        } else if (code == "big") {
            out.error = "too-big";
        } else if (code == "unpack") {
            out.error = "unpack";
        } else if (code == "name") {
            out.error = detail.find("already") != std::string::npos ? "exists" : "not-a-mod";
        } else {
            out.error = "importer";
            out.detail = code + (detail.empty() ? "" : ": " + detail);
        }
        return true;
    }
    return false;
}

std::vector<std::string> ImporterInstaller::Formats() const {
    std::vector<std::string> formats = importer_.formats.empty() ? std::vector<std::string>{"zip"} : importer_.formats;
    if (!importer_.folder_args.empty())
        for (const std::string &f : system::ReadableArchiveFormats())
            if (!HasFormat("." + f, formats)) formats.push_back(f);
    return formats;
}

std::optional<system::ProcessSpec> ImporterInstaller::Command(const fs::path &archive, const std::string &name, const std::string &variant,
                                                              const fs::path &folder) const {
    fs::path program;
    for (const std::string &candidate : importer_.program) {
        std::error_code ec;
        if (const fs::path p = places_.Path(candidate); fs::is_regular_file(p, ec)) {
            program = p;
            break;
        }
    }
    if (program.empty()) return std::nullopt;
    games::Placeholders places = places_;
    places.Set("archive", platform::ToUtf8(archive)).Set("folder", platform::ToUtf8(folder)).Set("name", name).Set("variant", variant);
    for (const games::ModImporter::Value &v : importer_.values) {
        std::string value = v.file.empty() ? std::string() : IniValueAnyCase(places_.Path(v.file), v.key);
        if (value.empty()) value = platform::ToUtf8(places_.Path(v.otherwise));
        places.Set(v.name, value);
    }
    system::ProcessSpec spec;
    spec.program = platform::ToUtf8(program);
    spec.args = places.Expand(importer_.args);
    for (const std::string &a : places.Expand(folder.empty() ? importer_.archive_args : importer_.folder_args)) spec.args.push_back(a);
    if (!name.empty())
        for (const std::string &a : places.Expand(importer_.name_args)) spec.args.push_back(a);
    if (!variant.empty())
        for (const std::string &a : places.Expand(importer_.variant_args)) spec.args.push_back(a);
    spec.cwd = platform::ToUtf8(places_.Install());
    spec.capture_output = true;
    spec.new_console = true;
    return spec;
}

InstallOutcome ImporterInstaller::Install(const fs::path &archive, const InstallOptions &options, const Progress &progress,
                                          const std::atomic<bool> &cancel) {
    // the folder is always named: the tool's own pick could be Infinity's online mod's
    const std::string name = FolderNameFor(options, options.variant, archive);
    if (name.empty()) return Failed("not-a-mod", "no name");
    if (IsOurs(spec_, name)) return Failed("ours", name);
    if (spec_.Hides(name)) return Failed("reserved", name);
    const fs::path target = spec_.mods_dir / platform::FromUtf8(name);
    std::error_code ec;
    if (fs::exists(target, ec) && !options.replace) {
        InstallOutcome out = Failed("exists", name);
        out.folder = name;
        return out;
    }
    // a RAR or 7z the tool would need unrar or bsdtar for: unpacked here, the tool given the folder
    const fs::path unpacked = spec_.mods_dir / platform::FromUtf8(".infinity-unpack-" + name);
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code e;
            if (!dir.empty()) fs::remove_all(dir, e);
        }
    } cleanup;
    if (!importer_.folder_args.empty() && system::SniffArchive(archive) != system::ArchiveFormat::Zip) {
        std::string error;
        system::ArchiveFault fault = system::ArchiveFault::None;
        const auto entries = system::ListArchive(archive, &error, &fault);
        if (!entries) return Failed(ArchiveError(fault), error);
        const ArchiveLook look = LookAtArchive(*entries, spec_.markers);
        if (!look.unsafe.empty()) return Failed("unsafe", look.unsafe);
        if (!look.locked.empty()) return Failed("encrypted", look.locked);
        if (look.TooBig()) return Failed("too-big", std::to_string(look.files) + " files, " + std::to_string(look.bytes >> 20) + " MB");
        fs::remove_all(unpacked, ec);
        cleanup.dir = unpacked;
        const double total = look.bytes ? static_cast<double>(look.bytes) : 1.0;
        const auto r = system::ExtractArchive(archive, unpacked, "", [&](uint64_t bytes) {
            if (progress) progress(0.5 * std::min(1.0, static_cast<double>(bytes) / total));
        }, cancel);
        if (!r.ok) return Failed(cancel.load() ? "cancelled" : ArchiveError(r.fault), r.error);
    }
    const auto spec = Command(archive, name, options.variant, cleanup.dir);
    if (!spec) return Failed("importer", "the recomp's mod tool is not there");
    // the tool refuses a folder that is there: the old one waits aside, and comes back when the new one fails
    const fs::path aside = spec_.mods_dir / platform::FromUtf8(".infinity-old-" + name);
    const bool replacing = fs::exists(target, ec);
    if (replacing) {
        fs::remove_all(aside, ec);
        fs::rename(target, aside, ec);
        if (ec) return Failed("unpack", "cannot move the old " + name + " aside");
    }
    auto put_back = [&] {
        if (!replacing) return;
        std::error_code e;
        fs::remove_all(target, e);
        fs::rename(aside, target, e);
    };
    if (progress && cleanup.dir.empty()) progress(0);
    std::mutex lock;
    InstallOutcome out = Failed("importer", "no answer");
    std::string error;
    auto process = processes_.Start(*spec, [&](const std::string &line) {
        const std::lock_guard guard(lock);
        if (!ApplyImporterLine(line, out)) log::Info("mods: {}", line);
    }, &error);
    if (!process) {
        put_back();
        return Failed("importer", error);
    }
    std::optional<int> code;
    while (!(code = process->Wait(200))) {
        if (cancel.load()) {
            process->Stop(true);
            process->Wait(5000);
            process.reset();
            put_back();
            return Failed("cancelled");
        }
    }
    process.reset(); // its output read to the end
    const std::lock_guard guard(lock);
    if (out.ok && *code != 0) out = Failed("importer", "exit " + std::to_string(*code));
    if (out.ok && IsOurs(spec_, out.folder)) out = Failed("ours", out.folder);
    if (!out.ok) {
        put_back();
        return out;
    }
    if (replacing) fs::remove_all(aside, ec);
    if (progress) progress(1);
    log::Info("mods: {} imported as {}", platform::ToUtf8(archive.filename()), out.folder);
    return out;
}

} // namespace infinity::core::mods
