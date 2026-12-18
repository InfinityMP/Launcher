#include "core/update/UpdatePackage.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <system_error>

#include <yyjson.h>

#include "core/games/JsonRead.h"
#include "core/platform/Paths.h"

namespace infinity::core::update {

namespace fs = std::filesystem;
namespace json = core::games::json;
using Op = PostInstallStep::Op;

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<Op> OpNamed(const std::string &name) {
    if (name == "mkdir") return Op::MakeFolder;
    if (name == "move") return Op::Move;
    if (name == "copy") return Op::Copy;
    if (name == "remove") return Op::Remove;
    return std::nullopt;
}

const char *OpName(Op op) {
    switch (op) {
    case Op::MakeFolder: return "mkdir";
    case Op::Move: return "move";
    case Op::Copy: return "copy";
    case Op::Remove: break;
    }
    return "remove";
}

// A move that also crosses disks (rename cannot): copied, then the source removed.
bool MoveAny(const fs::path &from, const fs::path &to, std::error_code &ec) {
    fs::rename(from, to, ec);
    if (!ec) return true;
    ec.clear();
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
    if (ec) return false;
    fs::remove_all(from, ec);
    return !ec;
}

} // namespace

fs::path ResolveUpdatePath(std::string_view path, const UpdateRoots &roots) {
    const fs::path *root = nullptr;
    std::string_view rest;
    for (const auto &[name, r] : {std::pair<std::string_view, const fs::path *>{"{install}", &roots.install}, {"{data}", &roots.data}})
        if (path.substr(0, name.size()) == name) root = r, rest = path.substr(name.size());
    if (!root || root->empty() || rest.empty() || (rest.front() != '/' && rest.front() != '\\')) return {};
    rest.remove_prefix(1);
    fs::path out = *root;
    size_t parts = 0;
    while (!rest.empty()) {
        const size_t cut = rest.find_first_of("/\\");
        const std::string_view part = rest.substr(0, cut);
        rest = cut == std::string_view::npos ? std::string_view() : rest.substr(cut + 1);
        if (part.empty() || part == ".") continue;
        if (part == ".." || part.find(':') != std::string_view::npos) return {}; // above the root; a drive or an NTFS stream
        out /= platform::FromUtf8(part);
        ++parts;
    }
    return parts ? out : fs::path();
}

std::optional<UpdateManifest> ParseUpdateManifest(std::string_view text, std::string *error) {
    auto fail = [&](std::string why) -> std::optional<UpdateManifest> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    yyjson_doc *doc = yyjson_read(text.data(), text.size(), 0);
    if (!doc) return fail("update.json is not JSON");
    struct Free {
        yyjson_doc *d;
        ~Free() { yyjson_doc_free(d); }
    } free_doc{doc};
    yyjson_val *root = yyjson_doc_get_root(doc);
    if (json::U64(root, "format") != 1) return fail("update.json: format 1 expected");
    UpdateManifest m;
    m.version = json::Str(root, "version");
    // the roots are only checked for their names here (any folder will do): the real ones come with the job
    const UpdateRoots probe{"i", "d"};
    yyjson_val *steps = json::Get(root, "post_install");
    if (steps && !yyjson_is_arr(steps)) return fail("update.json: post_install is not a list");
    size_t i, n;
    yyjson_val *s;
    yyjson_arr_foreach(steps, i, n, s) {
        const auto op = OpNamed(json::Str(s, "op"));
        if (!op) return fail("update.json: step " + std::to_string(i + 1) + " has an unknown op \"" + json::Str(s, "op") + "\"");
        PostInstallStep step;
        step.op = *op;
        step.optional = json::Bool(s, "optional");
        step.replace = json::Bool(s, "replace");
        const bool two = *op == Op::Move || *op == Op::Copy;
        if (two) step.from = json::Str(s, "from"), step.to = json::Str(s, "to");
        else step.path = json::Str(s, "path");
        for (const std::string *p : two ? std::vector<const std::string *>{&step.from, &step.to} : std::vector<const std::string *>{&step.path})
            if (ResolveUpdatePath(*p, probe).empty())
                return fail("update.json: step " + std::to_string(i + 1) + " names \"" + *p + "\", not a place under {install} or {data}");
        m.post_install.push_back(std::move(step));
    }
    return m;
}

std::string DescribeStep(const PostInstallStep &step) {
    if (step.op == Op::Move || step.op == Op::Copy) return std::string(OpName(step.op)) + " " + step.from + " -> " + step.to;
    return std::string(OpName(step.op)) + " " + step.path;
}

bool RunPostInstallStep(const PostInstallStep &step, const UpdateRoots &roots, std::string *error) {
    auto fail = [&](const std::string &why) {
        if (error) *error = DescribeStep(step) + ": " + why;
        return false;
    };
    std::error_code ec;
    switch (step.op) {
    case Op::MakeFolder: {
        const fs::path p = ResolveUpdatePath(step.path, roots);
        if (p.empty()) return fail("not a place under {install} or {data}");
        fs::create_directories(p, ec);
        return ec ? fail(ec.message()) : true;
    }
    case Op::Remove: {
        const fs::path p = ResolveUpdatePath(step.path, roots);
        if (p.empty()) return fail("not a place under {install} or {data}");
        fs::remove_all(p, ec); // nothing there is as good
        return ec ? fail(ec.message()) : true;
    }
    case Op::Move:
    case Op::Copy: {
        const fs::path from = ResolveUpdatePath(step.from, roots), to = ResolveUpdatePath(step.to, roots);
        if (from.empty() || to.empty()) return fail("not a place under {install} or {data}");
        if (!fs::exists(fs::symlink_status(from, ec))) return step.optional ? true : fail("nothing is there");
        fs::create_directories(to.parent_path(), ec);
        if (step.op == Op::Copy) {
            fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing | fs::copy_options::copy_symlinks, ec);
            return ec ? fail(ec.message()) : true;
        }
        if (fs::exists(fs::symlink_status(to, ec))) {
            if (!step.replace) return fail("something is already there");
            fs::remove_all(to, ec);
            if (ec) return fail(ec.message());
        }
        return MoveAny(from, to, ec) ? true : fail(ec.message());
    }
    }
    return fail("unknown op");
}

bool IsPlayerFile(const std::string &name) { return Lower(name) == "infinity.ini"; }

bool IsLauncherProgram(std::string_view file_name) {
    const std::string name = Lower(file_name);
    for (const char *known : {"infinity-launcher.exe", "infinity-launcher-windows-x64.exe", "infinity-launcher",
                              "infinity-launcher-linux-x86_64", "infinity-launcher-x86_64.appimage"})
        if (name == known) return true;
    return false;
}

std::string WriteUpdateJob(const UpdateJob &job) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    yyjson_mut_obj_add_int(doc, root, "pid", job.pid);
    yyjson_mut_obj_add_strcpy(doc, root, "package", platform::ToUtf8(job.package).c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "launcher", platform::ToUtf8(job.launcher).c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "install", platform::ToUtf8(job.roots.install).c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "data", platform::ToUtf8(job.roots.data).c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "from", job.from_version.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "version", job.version.c_str());
    yyjson_mut_obj_add_bool(doc, root, "relaunch", job.relaunch);
    yyjson_mut_val *args = yyjson_mut_arr(doc);
    for (const std::string &a : job.relaunch_args) yyjson_mut_arr_add_strcpy(doc, args, a.c_str());
    yyjson_mut_obj_add_val(doc, root, "args", args);
    size_t len = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &len);
    std::string out = text ? std::string(text, len) : std::string();
    std::free(text);
    yyjson_mut_doc_free(doc);
    return out;
}

std::optional<UpdateJob> ReadUpdateJob(std::string_view text, std::string *error) {
    yyjson_doc *doc = yyjson_read(text.data(), text.size(), 0);
    if (!doc) {
        if (error) *error = "the job is not JSON";
        return std::nullopt;
    }
    yyjson_val *root = yyjson_doc_get_root(doc);
    UpdateJob job;
    job.pid = static_cast<int64_t>(json::U64(root, "pid"));
    job.package = platform::FromUtf8(json::Str(root, "package"));
    job.launcher = platform::FromUtf8(json::Str(root, "launcher"));
    job.roots.install = platform::FromUtf8(json::Str(root, "install"));
    job.roots.data = platform::FromUtf8(json::Str(root, "data"));
    job.from_version = json::Str(root, "from");
    job.version = json::Str(root, "version");
    job.relaunch = json::Bool(root, "relaunch", true);
    job.relaunch_args = json::Strings(root, "args");
    const bool format = json::U64(root, "format") == 1;
    yyjson_doc_free(doc);
    const bool whole = format && !job.package.empty() && !job.launcher.empty() && !job.roots.install.empty() && !job.roots.data.empty() &&
                       job.launcher.is_absolute() && job.launcher.parent_path() == job.roots.install;
    if (!whole) {
        if (error) *error = "the job is not complete (format 1, package, launcher in install, data)";
        return std::nullopt;
    }
    return job;
}

} // namespace infinity::core::update
