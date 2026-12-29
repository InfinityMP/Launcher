#include "core/games/NupPackage.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "core/platform/Paths.h"
#include "core/system/Sha256.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

// The layout: a 0x80-byte header (magic, where the table is, its size and SHA-256), the table (titles, folders, files,
// the folders' lists, the names), the files' data, then each title's META.
constexpr char kMagic[] = {'N', 'U', 'P', 1}, kTable[] = {'T', 'O', 'C', 1};
constexpr uint64_t kHeader = 0x80, kTableHead = 0x30, kTitle = 0x40, kFolder = 24, kFile = 80;
constexpr uint64_t kMaxTable = 1ull << 30;
constexpr uint32_t kMaxTitles = 1024;
constexpr size_t kChunk = 4u << 20;
constexpr uint64_t kFlushEach = 256ull << 20;

uint64_t Pad16(uint64_t n) { return (n + 15) & ~15ull; }

template <class T> T Read(const char *at) { // a little-endian number, as both systems have them
    T v;
    std::memcpy(&v, at, sizeof v);
    return v;
}
template <class T> void Put(std::string &out, T v) { out.append(reinterpret_cast<const char *>(&v), sizeof v); }

// A file read in large pieces, forward: many small files that follow each other cost one read, also over a network.
class Source {
  public:
    explicit Source(const fs::path &path) : in_(path, std::ios::binary) {
        std::error_code ec;
        size_ = fs::file_size(path, ec);
        if (ec) size_ = 0;
    }
    uint64_t Size() const { return size_; }
    bool Has(uint64_t at, uint64_t n) const { return at <= size_ && n <= size_ - at; }
    // n (at most kChunk) bytes; null when they cannot be read. Good until the next call.
    const char *At(uint64_t at, size_t n) {
        if (!in_.is_open() || n > kChunk || !Has(at, n)) return nullptr;
        if (at < start_ || at + n > start_ + have_) {
            buffer_.resize(kChunk);
            in_.clear();
            in_.seekg(static_cast<std::streamoff>(at));
            in_.read(buffer_.data(), static_cast<std::streamsize>(std::min<uint64_t>(kChunk, size_ - at)));
            start_ = at, have_ = static_cast<uint64_t>(std::max<std::streamsize>(in_.gcount(), 0));
            if (have_ < n) return have_ = 0, nullptr;
        }
        return buffer_.data() + (at - start_);
    }
    bool Text(uint64_t at, uint64_t n, std::string *out) {
        if (!Has(at, n)) return false;
        out->clear();
        out->reserve(n);
        for (uint64_t done = 0; done < n;) {
            const size_t piece = static_cast<size_t>(std::min<uint64_t>(kChunk, n - done));
            const char *data = At(at + done, piece);
            if (!data) return false;
            out->append(data, piece), done += piece;
        }
        return true;
    }

  private:
    std::ifstream in_;
    std::vector<char> buffer_;
    uint64_t size_ = 0, start_ = 0, have_ = 0;
};

struct Head {
    uint64_t at = 0, folders = 0, files = 0, names = 0, names_size = 0;
    uint32_t titles = 0;
    uint64_t Folders() const { return kTableHead + titles * kTitle; }
    uint64_t Files() const { return Folders() + folders * kFolder; }
    uint64_t Lists() const { return Files() + files * kFile; }
};

std::optional<Head> ReadHead(Source &in) {
    const char *head = in.At(0, kHeader);
    if (!head || std::memcmp(head, kMagic, 4) != 0) return std::nullopt;
    Head h;
    h.at = Read<uint32_t>(head + 8);
    const char *table = in.At(h.at, kTableHead);
    if (!table || std::memcmp(table, kTable, 4) != 0) return std::nullopt;
    h.titles = Read<uint32_t>(table + 4);
    h.folders = Read<uint64_t>(table + 8), h.files = Read<uint64_t>(table + 16);
    h.names = Read<uint64_t>(table + 24), h.names_size = Read<uint64_t>(table + 32);
    if (!h.titles || h.titles > kMaxTitles || h.folders > kMaxTable / kFolder || h.files > kMaxTable / kFile || h.names > kMaxTable || h.names_size > kMaxTable)
        return std::nullopt;
    if (h.Lists() > h.names || !in.Has(h.at, h.names + h.names_size)) return std::nullopt;
    return h;
}

std::optional<std::vector<NupTitle>> ReadTitles(Source &in, const Head &h) {
    std::vector<NupTitle> out;
    for (uint32_t i = 0; i < h.titles; ++i) {
        const char *r = in.At(h.at + kTableHead + i * kTitle, kTitle);
        if (!r) return std::nullopt;
        NupTitle t;
        t.id = Read<uint64_t>(r), t.root = Read<uint32_t>(r + 8), t.version = Read<uint32_t>(r + 20);
        t.meta_at = Read<uint64_t>(r + 0x20), t.meta_size = Read<uint64_t>(r + 0x28);
        if (!in.Has(t.meta_at, t.meta_size) || t.meta_size > kMaxTable) return std::nullopt; // the end of the package: it is cut short
        out.push_back(t);
    }
    std::stable_sort(out.begin(), out.end(), [](const NupTitle &a, const NupTitle &b) { return a.version < b.version; });
    return out;
}

// A package's table, whole: its titles' files.
class Table {
  public:
    explicit Table(Source &in) : in_(in) {
        const auto head = ReadHead(in);
        ok_ = head && Whole(*head) && in.Text(head->at, head->names + head->names_size, &text_);
        if (ok_) head_ = *head;
    }
    // The files under a title's folder, by path; nullopt when the table makes no sense or a file is not all there.
    std::optional<std::map<std::string, NupFile>> FilesOf(const NupTitle &title) const {
        std::map<std::string, NupFile> out;
        if (!ok_) return std::nullopt;
        if (title.root >= head_.folders) return out;
        std::vector<std::pair<uint32_t, std::string>> todo{{title.root, ""}};
        std::set<uint32_t> seen;
        while (!todo.empty()) {
            const auto [folder, prefix] = std::move(todo.back());
            todo.pop_back();
            if (!seen.insert(folder).second) return std::nullopt; // a folder inside itself
            const char *f = text_.data() + head_.Folders() + folder * kFolder;
            const uint64_t first = Read<uint32_t>(f + 8), count = Read<uint32_t>(f + 12);
            if (head_.Lists() + (first + count) * 4 > head_.names) return std::nullopt;
            for (uint64_t k = first; k < first + count; ++k) {
                const uint32_t child = Read<uint32_t>(text_.data() + head_.Lists() + k * 4);
                const bool is_folder = child < head_.folders;
                if (!is_folder && child - head_.folders >= head_.files) return std::nullopt;
                const char *r = text_.data() + (is_folder ? head_.Folders() + child * kFolder : head_.Files() + (child - head_.folders) * kFile);
                const uint64_t name = Read<uint32_t>(r), length = Read<uint32_t>(r + 4);
                if (!length || name + length > head_.names_size) return std::nullopt;
                std::string path = prefix + text_.substr(head_.names + name, length);
                if (is_folder) {
                    todo.emplace_back(child, path + "/");
                    continue;
                }
                NupFile file;
                file.size = Read<uint64_t>(r + 8), file.at = Read<uint64_t>(r + 16), file.stored = Read<uint64_t>(r + 24);
                std::memcpy(file.sha256.data(), r + 0x20, 32);
                file.codec = static_cast<uint8_t>(r[0x40]);
                if (!in_.Has(file.at, file.stored)) return std::nullopt;
                file.path = path;
                if (!out.emplace(std::move(path), std::move(file)).second) return std::nullopt; // of two, one would be lost
            }
        }
        return out;
    }

  private:
    // The table is the one its header was written for: a damaged one would go on into a new package that looks right.
    bool Whole(const Head &head) const {
        const char *header = in_.At(0, kHeader);
        if (!header) return false;
        const uint64_t size = Read<uint64_t>(header + 0x10);
        std::array<uint8_t, 32> said;
        std::memcpy(said.data(), header + 0x18, said.size());
        std::string table;
        if (size < head.names + head.names_size || size > 2 * kMaxTable || !in_.Text(head.at, size, &table)) return false;
        system::Sha256 hash;
        hash.Update(table.data(), table.size());
        return hash.Final() == said;
    }

    Source &in_;
    Head head_;
    std::string text_;
    bool ok_ = false;
};

// The package being written. What is on the disk is made sure of now and then, so the time that takes shows as progress.
class Target {
  public:
    explicit Target(const fs::path &path) {
#if defined(_WIN32)
        file_ = _wfopen(path.c_str(), L"wb");
#else
        file_ = std::fopen(path.c_str(), "wb");
#endif
        if (file_) std::setvbuf(file_, nullptr, _IOFBF, 1u << 20);
    }
    ~Target() { Close(); }
    Target(const Target &) = delete;
    Target &operator=(const Target &) = delete;
    bool Write(const void *data, size_t n) {
        if (!file_ || std::fwrite(data, 1, n, file_) != n) return false;
        at_ += n;
        return at_ - flushed_ < kFlushEach || Flush();
    }
    bool PadTo(uint64_t to) {
        static constexpr char kZeros[16] = {};
        while (at_ < to)
            if (!Write(kZeros, static_cast<size_t>(std::min<uint64_t>(sizeof kZeros, to - at_)))) return false;
        return at_ == to;
    }
    bool Flush() {
        flushed_ = at_;
#if defined(_WIN32)
        return file_ && std::fflush(file_) == 0 && _commit(_fileno(file_)) == 0;
#else
        return file_ && std::fflush(file_) == 0 && fsync(fileno(file_)) == 0;
#endif
    }
    bool Close() {
        std::FILE *const file = std::exchange(file_, nullptr);
        return !file || std::fclose(file) == 0;
    }

  private:
    std::FILE *file_ = nullptr;
    uint64_t at_ = 0, flushed_ = 0;
};

struct Part { // a title being put in the new package
    Source *from = nullptr;
    NupTitle title;
    std::map<std::string, NupFile> files;
    std::string meta;
};

// The new package's table and header, and what of the parts goes where. Folders are numbered depth first and a folder's
// children are in the order of their names, as dumps have them; what has the same content is written once.
struct Layout {
    struct Copy {
        uint64_t at = 0;
        Source *from = nullptr;
        const NupFile *file = nullptr;
    };
    std::string head; // the header and the table
    std::vector<Copy> copies;
    uint64_t meta_at = 0, end = 0;

    explicit Layout(const std::vector<Part> &parts) {
        struct Node {
            std::map<std::string, Node> children; // by name, folders and files mixed
            const NupFile *file = nullptr;
        };
        struct Folder {
            std::string name;
            std::vector<std::pair<bool, uint32_t>> children; // a folder?, its number
        };
        struct Entry {
            std::string name;
            Source *from;
            const NupFile *file;
        };
        std::vector<Folder> folders;
        std::vector<Entry> files;
        std::vector<std::array<uint32_t, 3>> roots; // the title's folder, its exefs and romfs (none: one past the last)
        constexpr uint32_t kNone = UINT32_MAX;
        for (const Part &part : parts) {
            Node top;
            for (const auto &[path, file] : part.files) {
                Node *node = &top;
                for (size_t from = 0;;) {
                    const size_t slash = path.find('/', from);
                    node = &node->children[path.substr(from, slash - from)];
                    if (slash == std::string::npos) break;
                    from = slash + 1;
                }
                node->file = &file;
            }
            const auto number = [&](auto &&self, const std::string &name, const Node &node) -> uint32_t {
                const auto me = static_cast<uint32_t>(folders.size());
                folders.push_back({name, {}});
                std::vector<std::pair<bool, uint32_t>> children;
                for (const auto &[child, n] : node.children) {
                    if (!n.file) {
                        children.emplace_back(true, self(self, child, n));
                        continue;
                    }
                    files.push_back({child, part.from, n.file});
                    children.emplace_back(false, static_cast<uint32_t>(files.size() - 1));
                }
                folders[me].children = std::move(children);
                return me;
            };
            std::array<uint32_t, 3> root{number(number, "", top), kNone, kNone};
            for (const auto &[is_folder, i] : folders[root[0]].children)
                if (is_folder && folders[i].name == "exefs") root[1] = i;
                else if (is_folder && folders[i].name == "romfs") root[2] = i;
            roots.push_back(root);
        }

        std::string names, folder_records, file_records, lists;
        std::map<std::string, std::pair<uint32_t, uint32_t>> named;
        const auto name_of = [&](const std::string &name) {
            const auto [it, fresh] = named.try_emplace(name, static_cast<uint32_t>(names.size()), static_cast<uint32_t>(name.size()));
            if (fresh) names += name;
            return it->second;
        };
        const auto folder_count = static_cast<uint32_t>(folders.size());
        uint32_t listed = 0;
        for (const Folder &f : folders) {
            const auto [at, length] = name_of(f.name);
            Put(folder_records, at), Put(folder_records, length), Put(folder_records, listed), Put(folder_records, static_cast<uint32_t>(f.children.size()));
            Put(folder_records, uint64_t{0});
            for (const auto &[is_folder, i] : f.children) Put(lists, is_folder ? i : folder_count + i);
            listed += static_cast<uint32_t>(f.children.size());
        }
        std::vector<std::pair<uint32_t, uint32_t>> file_names;
        for (const Entry &f : files) file_names.push_back(name_of(f.name));
        const uint64_t names_at = kTableHead + parts.size() * kTitle + folders.size() * kFolder + files.size() * kFile + lists.size();
        const uint64_t table_size = Pad16(names_at + names.size());

        uint64_t at = kHeader + table_size;
        std::map<std::tuple<std::array<uint8_t, 32>, uint64_t, uint64_t, uint8_t>, uint64_t> placed;
        for (size_t i = 0; i < files.size(); ++i) {
            const NupFile &f = *files[i].file;
            const auto [it, fresh] = placed.try_emplace({f.sha256, f.size, f.stored, f.codec}, at);
            if (fresh) copies.push_back({at, files[i].from, &f}), at = Pad16(at + f.stored);
            Put(file_records, file_names[i].first), Put(file_records, file_names[i].second);
            Put(file_records, f.size), Put(file_records, it->second), Put(file_records, f.stored);
            file_records.append(reinterpret_cast<const char *>(f.sha256.data()), 32);
            file_records.push_back(static_cast<char>(f.codec));
            file_records.append(15, '\0');
        }
        meta_at = end = at;
        std::string titles;
        for (size_t i = 0; i < parts.size(); ++i) {
            const uint64_t size = parts[i].meta.size();
            const auto or_none = [&](uint32_t folder) { return folder == kNone ? folder_count : folder; };
            Put(titles, parts[i].title.id), Put(titles, roots[i][0]), Put(titles, or_none(roots[i][1])), Put(titles, or_none(roots[i][2]));
            Put(titles, parts[i].title.version), Put(titles, static_cast<uint32_t>(i)), Put(titles, uint32_t{0});
            Put(titles, size ? end : uint64_t{0}), Put(titles, size);
            titles.resize((i + 1) * kTitle, '\0');
            end += size;
        }
        std::string table(kTable, sizeof kTable);
        Put(table, static_cast<uint32_t>(parts.size()));
        Put(table, static_cast<uint64_t>(folders.size())), Put(table, static_cast<uint64_t>(files.size())), Put(table, names_at), Put(table, static_cast<uint64_t>(names.size()));
        table.resize(kTableHead, '\0');
        table += titles + folder_records + file_records + lists + names;
        table.resize(table_size, '\0');

        system::Sha256 hash;
        hash.Update(table.data(), table.size());
        const auto digest = hash.Final();
        head.assign(kMagic, sizeof kMagic);
        Put(head, uint32_t{0x10080}), Put(head, static_cast<uint32_t>(kHeader)), Put(head, uint32_t{0}), Put(head, table_size);
        head.append(reinterpret_cast<const char *>(digest.data()), digest.size());
        Put(head, kHeader + table_size), Put(head, end), Put(head, static_cast<uint64_t>(parts.size()));
        head.resize(kHeader, '\0');
        head += table;
    }
};

class Maker {
  public:
    Maker(const NupProgressHandler &progress, const std::atomic<bool> &cancel, NupFault &fault) : progress_(progress), cancel_(cancel), fault_(fault) {}

    bool Make(const fs::path &part, const std::vector<NupPick> &picks) {
        std::map<fs::path, std::pair<std::unique_ptr<Source>, std::unique_ptr<Table>>> open;
        std::vector<Part> parts;
        Tell(NupProgress::Step::Read, 0, picks.size());
        for (const NupPick &pick : picks) {
            if (cancel_) return Fail("cancelled", "");
            auto &[source, table] = open[pick.from];
            if (!source) source = std::make_unique<Source>(pick.from), table = std::make_unique<Table>(*source);
            Part p;
            p.from = source.get(), p.title = pick.title;
            auto files = table->FilesOf(pick.title);
            if (!files || files->empty() || !source->Text(pick.title.meta_at, pick.title.meta_size, &p.meta)) return Unreadable(pick.from);
            p.files = std::move(*files);
            parts.push_back(std::move(p));
            Tell(NupProgress::Step::Read, parts.size(), picks.size());
        }
        const Layout layout(parts);
        for (auto &[path, one] : open)
            for (const Part &p : parts)
                if (p.from == one.first.get()) names_[p.from] = path;
        return Write(part, layout, parts) && Check(part, layout, parts);
    }

  private:
    bool Fail(const char *code, std::string detail) {
        fault_ = {code, std::move(detail)};
        return false;
    }
    bool Unreadable(const fs::path &file) { return Fail("nup-read", platform::ToUtf8(file.filename())); }
    void Tell(NupProgress::Step step, uint64_t done, uint64_t total) const {
        if (progress_) progress_({step, done, total});
    }

    bool Write(const fs::path &file, const Layout &layout, const std::vector<Part> &parts) {
        Tell(NupProgress::Step::Write, 0, layout.end);
        Target out(file);
        const auto disk = [&] { return Fail("disk", platform::ToUtf8(file)); };
        if (!out.Write(layout.head.data(), layout.head.size())) return disk();
        for (const Layout::Copy &c : layout.copies) {
            if (!out.PadTo(c.at)) return disk();
            for (uint64_t done = 0; done < c.file->stored;) {
                if (cancel_) return Fail("cancelled", "");
                const size_t n = static_cast<size_t>(std::min<uint64_t>(kChunk, c.file->stored - done));
                const char *data = c.from->At(c.file->at + done, n);
                if (!data) return Unreadable(names_.at(c.from));
                if (!out.Write(data, n)) return disk();
                done += n;
                if (n == kChunk) Tell(NupProgress::Step::Write, c.at + done, layout.end);
            }
            if (c.at + c.file->stored - told_ >= kChunk) Tell(NupProgress::Step::Write, told_ = c.at + c.file->stored, layout.end);
        }
        if (!out.PadTo(layout.meta_at)) return disk();
        for (const Part &p : parts)
            if (!p.meta.empty() && !out.Write(p.meta.data(), p.meta.size())) return disk();
        if (!out.Flush() || !out.Close()) return disk(); // the originals may go after this: it is on the disk, not on its way
        Tell(NupProgress::Step::Write, layout.end, layout.end);
        return true;
    }

    // Read back as any reader would: the same titles, the same files with the same records, the same bytes.
    bool Check(const fs::path &file, const Layout &layout, const std::vector<Part> &parts) {
        const auto differs = [&](const std::string &what) { return Fail("nup-check", what); };
        uint64_t total = 0, done = 0, told = 0;
        for (const Part &p : parts)
            for (const auto &[path, f] : p.files) total += f.stored;
        Tell(NupProgress::Step::Check, 0, total);
        Source in(file);
        const auto head = ReadHead(in);
        const auto titles = head ? ReadTitles(in, *head) : std::nullopt;
        if (!titles || titles->size() != parts.size() || in.Size() != layout.end) return differs("the table of contents");
        const Table table(in);
        for (size_t i = 0; i < parts.size(); ++i) {
            const Part &want = parts[i];
            const NupTitle &title = (*titles)[i];
            const auto files = table.FilesOf(title);
            if (title.id != want.title.id || title.version != want.title.version || !files || files->size() != want.files.size()) return differs("the list of files");
            std::vector<std::pair<const NupFile *, const NupFile *>> pairs;
            for (const auto &[path, f] : *files) {
                const auto it = want.files.find(path);
                if (it == want.files.end() || it->second.size != f.size || it->second.stored != f.stored || it->second.sha256 != f.sha256 || it->second.codec != f.codec)
                    return differs(path);
                pairs.emplace_back(&f, &it->second);
            }
            std::sort(pairs.begin(), pairs.end(), [](const auto &a, const auto &b) { return a.first->at < b.first->at; });
            for (const auto &[now, was] : pairs)
                for (uint64_t at = 0; at < now->stored;) {
                    if (cancel_) return Fail("cancelled", "");
                    const size_t n = static_cast<size_t>(std::min<uint64_t>(kChunk, now->stored - at));
                    const char *a = in.At(now->at + at, n), *b = want.from->At(was->at + at, n);
                    if (!b) return Unreadable(names_.at(want.from));
                    if (!a || std::memcmp(a, b, n) != 0) return differs(now->path);
                    at += n, done += n;
                    if (done - told >= kChunk) Tell(NupProgress::Step::Check, told = done, total);
                }
            std::string meta;
            if (!in.Text(title.meta_at, title.meta_size, &meta) || meta != want.meta) return differs("META");
        }
        Tell(NupProgress::Step::Check, total, total);
        return true;
    }

    const NupProgressHandler &progress_;
    const std::atomic<bool> &cancel_;
    NupFault &fault_;
    std::map<const Source *, fs::path> names_;
    uint64_t told_ = 0;
};

} // namespace

std::optional<std::vector<NupTitle>> ListNup(const fs::path &nup) {
    Source in(nup);
    const auto head = ReadHead(in);
    return head ? ReadTitles(in, *head) : std::nullopt;
}

bool MakeNup(const fs::path &file, const std::vector<NupPick> &titles, const NupProgressHandler &progress, const std::atomic<bool> &cancel, NupFault *fault) {
    NupFault unsaid;
    NupFault &why = fault ? *fault : unsaid;
    std::vector<NupPick> sorted = titles; // oldest first, as they are read back
    std::stable_sort(sorted.begin(), sorted.end(), [](const NupPick &a, const NupPick &b) { return a.title.version < b.title.version; });
    std::error_code ec;
    if (sorted.empty() || fs::exists(file, ec)) {
        why = {"disk", platform::ToUtf8(file)}; // never over a file that is there
        return false;
    }
    fs::path part = file;
    part += ".part";
    bool ok = Maker(progress, cancel, why).Make(part, sorted);
    if (ok) {
        fs::rename(part, file, ec);
        if (ec) why = {"disk", platform::ToUtf8(file) + ": " + ec.message()}, ok = false;
    }
    if (!ok) fs::remove(part, ec);
    return ok;
}

} // namespace infinity::core::games
