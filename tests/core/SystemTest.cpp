#include <doctest/doctest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>

#include <miniz.h>

#include "core/system/Archive.h"
#include "core/system/Download.h"
#include "core/system/Sha256.h"

namespace fs = std::filesystem;
using namespace infinity::core::system;

namespace {

fs::path TempDir(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string Hash(const std::string &s) {
    Sha256 sha;
    sha.Update(s.data(), s.size());
    return sha.FinalHex();
}

void MakeZip(const fs::path &zip, std::initializer_list<std::pair<const char *, const char *>> entries) {
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&a, name, data, std::char_traits<char>::length(data), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

} // namespace

TEST_CASE("sha-256 of known texts") {
    CHECK(Hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Hash(std::string(1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    const fs::path dir = TempDir("sha");
    std::ofstream(dir / "f.bin", std::ios::binary) << "abc";
    CHECK(Sha256File(dir / "f.bin") == Hash("abc"));
}

TEST_CASE("zip: unpacks under strip, and refuses entries that leave the folder") {
    const fs::path dir = TempDir("zip");
    std::atomic<bool> cancel{false};
    MakeZip(dir / "ok.zip", {{"mkw-recomp/mkw.exe", "exe"}, {"mkw-recomp/setup/a.py", "py"}, {"README.txt", "skipped"}});
    const ExtractResult ok = ExtractArchive(dir / "ok.zip", dir / "out", "mkw-recomp/", {}, cancel);
    CHECK(ok.ok);
    CHECK(ok.files == 2);
    CHECK(fs::exists(dir / "out" / "mkw.exe"));
    CHECK(fs::exists(dir / "out" / "setup" / "a.py"));
    CHECK_FALSE(fs::exists(dir / "out" / "README.txt"));

    MakeZip(dir / "evil.zip", {{"../evil.txt", "x"}});
    const ExtractResult evil = ExtractArchive(dir / "evil.zip", dir / "out2", "", {}, cancel);
    CHECK_FALSE(evil.ok);
    CHECK_FALSE(fs::exists(dir / "evil.txt"));
}

#include "core/system/HttpDownloader.h"

// Fetches a real pinned release over the network: run by hand (infinity_tests -tc="*network*" --no-skip).
TEST_CASE("network: the pinned MKWMP mod downloads and matches its SHA-256" * doctest::skip()) {
    const fs::path dir = TempDir("network");
    HttpDownloader downloader;
    std::atomic<bool> cancel{false};
    DownloadRequest req;
    req.url = "https://github.com/InfinityMP/MKWRecompMP/releases/download/v2.0.15/mkwmp-mod-2.0.15.zip";
    req.destination = dir / "mkwmp-mod-2.0.15.zip";
    req.expected_size = 12359383;
    req.expected_sha256 = "b59c46b8581d95909fcb88f9dc98bd05b356ffe9bf2568baaee54d7da8acad60";
    const DownloadResult ok = downloader.Download(req, {}, cancel);
    CHECK_MESSAGE(ok.Ok(), ok.error);
    CHECK(fs::file_size(req.destination) == 12359383);

    // a wrong pin: refused, and nothing is kept
    fs::remove(req.destination);
    req.expected_sha256 = std::string(64, '0');
    const DownloadResult bad = downloader.Download(req, {}, cancel);
    CHECK(bad.status == DownloadResult::Status::HashMismatch);
    CHECK_FALSE(fs::exists(req.destination));
}
