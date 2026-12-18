#include "core/games/NspExtractor.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <fstream>
#include <memory>
#include <system_error>
#include <utility>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

constexpr const char *kToolVersion = "1.9.2";

// nstool's release for a platform, pinned; null where it has none.
const ReleaseAsset *ToolAsset(Platform host) {
    static const ReleaseAsset windows{"jakcron/nstool", "v1.9.2", "nstool-v1.9.2-win_x64.zip", 487087,
                                      "34659dc47249a3c00f7fc88a11f4e5ba14dfbec0a6a96b4f3f71368a7e1c9374", AssetKind::Archive, ""};
    static const ReleaseAsset linux_x64{"jakcron/nstool", "v1.9.2", "nstool-v1.9.2-ubuntu_x86_64.zip", 1261583,
                                        "2ab1d484d79199d1bb428cb920a49cece0ae4d7129c80120eaf48b7361785351", AssetKind::Archive, ""};
    switch (host) {
    case Platform::WindowsX64: return &windows;
    case Platform::LinuxX64: return &linux_x64;
    case Platform::LinuxArm64: break;
    }
    return nullptr;
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// The value of nstool's "  <name>:   <value>" line; nullopt for another line.
std::optional<std::string> Field(const std::string &line, const std::string &name) {
    const size_t start = line.find_first_not_of(' ');
    if (start == std::string::npos || line.compare(start, name.size() + 1, name + ":") != 0) return std::nullopt;
    const size_t value = line.find_first_not_of(' ', start + name.size() + 1);
    if (value == std::string::npos) return std::string();
    return line.substr(value, line.find_last_not_of(" \r") - value + 1);
}

uint64_t Le(const unsigned char *p, int bytes) {
    uint64_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) v = v << 8 | p[i];
    return v;
}

} // namespace

std::vector<ManifestInput> NspInputs(const NspCopy &copy) {
    auto file = [](const char *id, const char *role, const char *extension) {
        ManifestInput in;
        in.id = id;
        in.role = role;
        in.file = true;
        in.extensions = {extension};
        return in;
    };
    std::vector<ManifestInput> inputs = {file(kNspKeys, "key", "keys"), file(kNspGame, "game", "nsp")};
    inputs.front().shared = "switch.prod-keys"; // as Recomp Launcher's manifests name it
    if (!copy.update.empty()) inputs.push_back(file(kNspUpdate, "update", "nsp"));
    return inputs;
}

bool NspToolAvailable(Platform host) { return ToolAsset(host) != nullptr; }

std::optional<std::vector<NspFile>> ListNsp(const fs::path &nsp) {
    std::error_code ec;
    const uint64_t length = fs::file_size(nsp, ec);
    std::ifstream in(nsp, std::ios::binary);
    std::array<unsigned char, 16> head{};
    if (ec || !in.read(reinterpret_cast<char *>(head.data()), head.size()) || std::string(head.begin(), head.begin() + 4) != "PFS0") return std::nullopt;
    const uint64_t count = Le(&head[4], 4), names_size = Le(&head[8], 4);
    if (count == 0 || count > 4096 || names_size > (1u << 20)) return std::nullopt;
    std::vector<unsigned char> entries(count * 24);
    std::string names(names_size, '\0');
    if (!in.read(reinterpret_cast<char *>(entries.data()), static_cast<std::streamsize>(entries.size())) ||
        !in.read(names.data(), static_cast<std::streamsize>(names.size())))
        return std::nullopt;
    const uint64_t data = 16 + entries.size() + names.size();
    std::vector<NspFile> files;
    for (uint64_t i = 0; i < count; ++i) {
        const unsigned char *e = &entries[i * 24];
        const uint64_t offset = Le(e, 8), size = Le(e + 8, 8), name = Le(e + 16, 4);
        if (name >= names.size() || offset > length || size > length || data + offset + size > length) return std::nullopt; // cut short
        NspFile f{names.c_str() + name, data + offset, size};
        // a plain file name: it is written under a folder of ours
        if (f.name.empty() || f.name.find_first_of("/\\:") != std::string::npos || f.name.front() == '.') return std::nullopt;
        files.push_back(std::move(f));
    }
    return files;
}

NcaFacts ParseNcaInfo(const std::vector<std::string> &lines) {
    NcaFacts facts;
    bool header = false, locked = false;
    for (const std::string &line : lines) {
        if (line.find("[NCA Header]") != std::string::npos) header = true;
        else if (const auto type = Field(line, "Content Type")) facts.program = *type == "Program";
        else if (const auto id = Field(line, "ProgID")) facts.title_id = Lower(id->starts_with("0x") ? id->substr(2) : *id);
        else if (line.find("NCA Partition") != std::string::npos && line.find("not readable") != std::string::npos) {
            if (line.find("Base NCA not supplied") != std::string::npos) facts.needs_base = true;
            else locked = true;
        }
    }
    facts.readable = header && !locked;
    return facts;
}

// One extraction: what its steps share.
struct NspExtractor::Run {
    system::IDownloader &downloader;
    system::IProcessLauncher &processes;
    const Request &request;
    const Progress &progress;
    const std::atomic<bool> &cancel;
    Fault &fault;

    fs::path tool;
    std::vector<fs::path> tickets;
    uint64_t done = 0, total = 1; // bytes: each NSP's content copied out, then about as much written

    struct Content {
        fs::path nsp, nca;
        uint64_t size = 0;
        NcaFacts facts;
    };

    bool Fail(const char *code, const std::string &detail) {
        fault = cancel ? Fault{"cancelled", ""} : Fault{code, detail};
        return false;
    }
    static std::string Name(const fs::path &file) { return platform::ToUtf8(file.filename()); }
    void Tell(const char *step, uint64_t more = 0) { progress(std::min(0.99, static_cast<double>(done + more) / static_cast<double>(total)), step); }

    bool GetTool() {
        const ReleaseAsset *asset = ToolAsset(request.host);
        if (!asset) return Fail("missing", "nstool");
        const fs::path dir = request.tools / (std::string("nstool-") + kToolVersion);
        tool = dir / (request.host == Platform::WindowsX64 ? "nstool.exe" : "nstool");
        std::error_code ec;
        if (fs::is_regular_file(tool, ec)) return true;
        system::DownloadRequest get;
        get.url = asset->Url();
        get.destination = request.downloads / asset->name;
        get.expected_size = asset->size;
        get.expected_sha256 = asset->sha256;
        const auto got = downloader.Download(get, {}, cancel);
        using S = system::DownloadResult::Status;
        if (!got.Ok())
            return Fail(got.status == S::HashMismatch || got.status == S::SizeMismatch ? "hash" : got.status == S::Disk ? "disk" : "download",
                        asset->name + ": " + got.error);
        const auto unpacked = system::ExtractArchive(get.destination, dir, "", {}, cancel);
        fs::remove(get.destination, ec);
        if (!unpacked.ok || !fs::is_regular_file(tool, ec)) return Fail("missing", "nstool: " + unpacked.error);
        if (request.host != Platform::WindowsX64) platform::MakeExecutable(tool);
        log::Info("nsp: nstool {} installed", kToolVersion);
        return true;
    }

    // nstool run with the keys and the tickets; its exit code, nullopt when it did not run or was stopped.
    std::optional<int> Tool(const std::vector<std::string> &args, const system::IProcessLauncher::LineHandler &on_line) {
        system::ProcessSpec spec;
        spec.program = platform::ToUtf8(tool);
        spec.args = {"-k", platform::ToUtf8(request.files.at(kNspKeys))};
        for (const fs::path &t : tickets) spec.args.insert(spec.args.end(), {"--tik", platform::ToUtf8(t)});
        spec.args.insert(spec.args.end(), args.begin(), args.end());
        spec.cwd = platform::ToUtf8(request.work);
        spec.env["HOME"] = spec.env["USERPROFILE"] = spec.cwd; // the keys given, never others it finds in ~/.switch
        spec.capture_output = true;
        spec.new_console = true;
        std::string error;
        const auto process = processes.Start(spec, on_line, &error);
        if (!process) {
            Fail("missing", "nstool: " + error);
            return std::nullopt;
        }
        std::optional<int> code;
        while (!(code = process->Wait(200)))
            if (cancel) process->Stop(true);
        return cancel ? std::nullopt : code;
    }

    bool CopyOut(const fs::path &nsp, const NspFile &file, const fs::path &to) {
        std::ifstream in(nsp, std::ios::binary);
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        in.seekg(static_cast<std::streamoff>(file.offset));
        std::vector<char> buffer(4u << 20);
        for (uint64_t left = file.size; left > 0;) {
            if (cancel) return Fail("cancelled", "");
            const auto want = static_cast<std::streamsize>(std::min<uint64_t>(left, buffer.size()));
            if (!in.read(buffer.data(), want)) return Fail("nsp-read", Name(nsp));
            if (!out.write(buffer.data(), want)) return Fail("disk", platform::ToUtf8(to));
            left -= static_cast<uint64_t>(want);
            Tell("nsp-copy", file.size - left);
        }
        if (!out.flush()) return Fail("disk", platform::ToUtf8(to));
        return true;
    }

    // The NSP's program content copied out: its largest, checked to be it (else the next).
    bool TakeProgram(const fs::path &nsp, const std::vector<NspFile> &files, const char *folder, Content *content) {
        const fs::path dir = request.work / folder;
        std::error_code ec;
        fs::create_directories(dir, ec);
        std::vector<NspFile> contents;
        for (const NspFile &f : files) {
            const std::string name = Lower(f.name);
            if (name.ends_with(".tik")) {
                const uint64_t kept = done;
                if (!CopyOut(nsp, f, dir / platform::FromUtf8(f.name))) return false;
                done = kept;
                tickets.push_back(dir / platform::FromUtf8(f.name));
            } else if (name.ends_with(".nca") && !name.ends_with(".cnmt.nca")) {
                contents.push_back(f);
            }
        }
        std::sort(contents.begin(), contents.end(), [](const NspFile &a, const NspFile &b) { return a.size > b.size; });
        bool locked = contents.empty() ? false : true;
        for (const NspFile &f : contents) {
            const fs::path nca = dir / platform::FromUtf8(f.name);
            if (!CopyOut(nsp, f, nca)) return false;
            std::vector<std::string> lines;
            const auto code = Tool({platform::ToUtf8(nca)}, [&](const std::string &line) { lines.push_back(line); });
            if (!code) return fault.code.empty() ? Fail("cancelled", "") : false;
            const NcaFacts facts = ParseNcaInfo(lines);
            if (*code != 0 || (facts.program && !facts.readable)) break; // the keys do not open it
            locked = false;
            if (facts.program) {
                *content = {nsp, nca, f.size, facts};
                done += f.size;
                return true;
            }
            fs::remove(nca, ec);
        }
        return locked ? Fail("nsp-keys", "") : Fail("nsp-read", Name(nsp));
    }

    std::optional<fs::path> Go() {
        std::error_code ec;
        for (const auto &[id, path] : request.files)
            if (!fs::is_regular_file(path, ec)) return Fail("missing", platform::ToUtf8(path)), std::nullopt;
        if (!request.files.contains(kNspKeys) || !request.files.contains(kNspGame)) return Fail("missing", "NSP"), std::nullopt;
        fs::remove_all(request.work, ec);
        fs::create_directories(request.work, ec);

        // what each NSP holds, and the room it takes: its program copied out, and about as much extracted
        const bool updated = request.files.contains(kNspUpdate);
        std::vector<std::pair<fs::path, std::vector<NspFile>>> nsps;
        uint64_t bytes = 0;
        for (const char *id : {kNspGame, kNspUpdate}) {
            if (!request.files.contains(id)) continue;
            const fs::path &nsp = request.files.at(id);
            auto files = ListNsp(nsp);
            if (!files) return Fail("nsp-read", Name(nsp)), std::nullopt;
            uint64_t largest = 0;
            for (const NspFile &f : *files) largest = std::max(largest, f.size);
            bytes += largest;
            nsps.emplace_back(nsp, std::move(*files));
        }
        total = std::max<uint64_t>(bytes * 2, 1);
        const fs::space_info space = fs::space(request.work, ec);
        const uint64_t need = total + (1ull << 30);
        if (!ec && space.available < need) return Fail("disk", std::format("{:.1f} GB", static_cast<double>(need) / 1e9)), std::nullopt;
        Tell("nsp-copy");
        if (!GetTool()) return std::nullopt;

        std::vector<Content> contents(nsps.size());
        for (size_t i = 0; i < nsps.size(); ++i)
            if (!TakeProgram(nsps[i].first, nsps[i].second, i == 0 ? "game" : "update", &contents[i])) return std::nullopt;
        // given the other way around: it does not matter
        if (updated && contents[0].facts.needs_base && !contents[1].facts.needs_base) std::swap(contents[0], contents[1]);
        for (size_t i = 0; i < contents.size(); ++i) {
            const bool other_game = !request.title_id.empty() && contents[i].facts.title_id != Lower(request.title_id);
            if (other_game || contents[i].facts.needs_base != (i == 1)) return Fail("nsp-file", Name(contents[i].nsp)), std::nullopt;
        }

        // the program's code and files (its sections 0 and 1), the update's over the game's
        const fs::path copy = request.work / "copy";
        fs::create_directories(copy, ec);
        std::vector<std::string> args;
        if (updated) args = {"--basenca", platform::ToUtf8(contents[0].nca)};
        args.insert(args.end(), {"-x", "/0", platform::ToUtf8(copy / "exefs"), "-x", "/1", platform::ToUtf8(copy / "romfs")});
        args.push_back(platform::ToUtf8(contents.back().nca));
        Tell("nsp-merge");
        std::string last, said;
        uint64_t written = 0;
        bool locked = false;
        const auto code = Tool(args, [&](const std::string &line) {
            if (line.starts_with("Saving ")) { // "Saving <file>...": the one before it is whole
                std::error_code none;
                if (!last.empty()) {
                    const uint64_t size = fs::file_size(platform::FromUtf8(last), none);
                    if (!none) written += size;
                }
                last = line.substr(7, line.rfind("...") == std::string::npos ? std::string::npos : line.rfind("...") - 7);
                Tell("nsp-merge", std::min(written, bytes));
            } else if (line.find("not readable") != std::string::npos) {
                locked = true;
            } else if (line.find("ERROR]") != std::string::npos) {
                said = line;
            }
        });
        if (!code) return fault.code.empty() ? Fail("cancelled", "") : false, std::nullopt;
        for (const Content &c : contents) fs::remove(c.nca, ec);
        if (locked) return Fail("nsp-keys", ""), std::nullopt;
        if (*code != 0) return Fail("unpack", said.empty() ? std::format("nstool: {}", *code) : said), std::nullopt;
        if (!fs::is_regular_file(copy / "exefs" / "main", ec) || !fs::is_directory(copy / "romfs", ec) || fs::is_empty(copy / "romfs", ec))
            return Fail("nsp-read", Name(contents.back().nsp)), std::nullopt;
        log::Info("nsp: the copy is extracted{}", updated ? ", its update applied" : "");
        progress(1, "nsp-merge");
        return copy;
    }
};

std::optional<fs::path> NspExtractor::Extract(const Request &request, const Progress &progress, const std::atomic<bool> &cancel, Fault *fault) {
    *fault = {};
    Run run{.downloader = downloader_, .processes = processes_, .request = request, .progress = progress, .cancel = cancel, .fault = *fault,
            .tool = {}, .tickets = {}};
    return run.Go();
}

} // namespace infinity::core::games
