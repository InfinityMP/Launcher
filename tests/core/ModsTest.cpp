#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <thread>

#include <miniz.h>

#include "ArchiveFixtures.h"
#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameDescriptor.h"
#include "core/games/InstallInspector.h"
#include "core/games/PlayPreparation.h"
#include "core/mods/GameBanana.h"
#include "core/mods/ModArchive.h"
#include "core/mods/ModInstall.h"
#include "core/mods/ModJob.h"
#include "core/mods/ModStore.h"
#include "core/platform/Paths.h"
#include "core/system/Md5.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::mods;

namespace {

fs::path Fresh(const std::string &name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "mods" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void MakeZip(const fs::path &zip, const std::map<std::string, std::string> &entries) {
    mz_zip_archive a{};
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    for (const auto &[name, data] : entries)
        REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

void Write(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

system::ArchiveEntry Entry(std::string name, bool folder = false) {
    system::ArchiveEntry e;
    e.name = std::move(name);
    e.folder = folder;
    e.size = folder ? 0 : 10;
    return e;
}

const std::vector<std::string> kMarkers = {"romfs", "exefs", "plugin", "mod.json"};

ModStoreSpec Spec(const fs::path &dir) {
    ModStoreSpec spec;
    spec.mods_dir = dir / "mods";
    spec.list_file = dir / "game.ini";
    spec.list.section = "launcher";
    spec.list.key = "mods";
    spec.markers = kMarkers;
    spec.ours_id = "testmp";
    spec.ours_name = "TestMP";
    return spec;
}

// What GameBanana's apiv11 answers, cut down from real answers (Mario Kart World, 12/2026).
const char *kList = R"({"_aMetadata":{"_nRecordCount":210,"_bIsComplete":false,"_nPerpage":20},"_aRecords":[
 {"_idRow":738144,"_sModelName":"Mod","_sName":"Performance Mod","_sProfileUrl":"https:\/\/gamebanana.com\/mods\/738144",
  "_aPreviewMedia":{"_aImages":[{"_sType":"screenshot","_sBaseUrl":"https:\/\/images.gamebanana.com\/img\/ss\/mods",
   "_sFile":"6af0ff5ee0e6c.jpg","_sFile220":"220-90_6af0ff5ee0e6c.jpg"}]},
  "_aSubmitter":{"_idRow":1686749,"_sName":"lintu!"},"_aGame":{"_idRow":22152,"_sName":"Mario Kart World"},
  "_aRootCategory":{"_sName":"Other\/Misc"},"_sVersion":"1.0.0","_sInitialVisibility":"show","_bHasContentRatings":false,
  "_nLikeCount":13,"_nViewCount":4318},
 {"_idRow":741887,"_sModelName":"Mod","_sName":"Roy &amp; Co","_sProfileUrl":"https:\/\/gamebanana.com\/mods\/741887",
  "_aSubmitter":{"_sName":"someone"},"_aRootCategory":{"_sName":"Characters"},"_sInitialVisibility":"warn",
  "_bHasContentRatings":true,"_nViewCount":495},
 {"_idRow":5,"_sModelName":"Sound","_sName":"Not a mod"}]})";

const char *kProfile = R"({"_idRow":738144,"_sName":"Performance Mod","_sProfileUrl":"https://gamebanana.com/mods/738144",
 "_aPreviewMedia":{"_aImages":[{"_sBaseUrl":"https://images.gamebanana.com/img/ss/mods","_sFile":"6af0ff5ee0e6c.jpg",
   "_sFile530":"530-90_6af0ff5ee0e6c.jpg"},{"_sBaseUrl":"https://images.gamebanana.com/img/ss/mods","_sFile":"6af0ff6534790.jpg"}]},
 "_sInitialVisibility":"show","_nDownloadCount":11461,
 "_aFiles":[{"_idRow":1882164,"_sFile":"mkw_performance_mod_v1.zip","_nFilesize":2379213,
   "_sDownloadUrl":"https://gamebanana.com/dl/1882164","_sMd5Checksum":"02723AA46EF1C0866CCB7864D9043CB3",
   "_sAvResult":"clean","_nDownloadCount":11460,"_sDescription":"Initial release"},
  {"_idRow":2,"_sFile":"evil.zip","_nFilesize":1,"_sDownloadUrl":"https://example.com/dl/2","_sAvResult":"clean"}],
 "_sLicense":"<a rel=\"license\" href=\"http://creativecommons.org/licenses/by-nc-nd/4.0/\"><img alt=\"Creative Commons License\" /></a>",
 "_sText":"This is a mod that fine tunes some settings!<br><br>What exactly has been modified?<br><ul><li>World Density</li><li>Internal resolution (Light &gt;1080p)</li></ul>",
 "_nLikeCount":13,"_nViewCount":4318,"_sVersion":"1.0.0","_aSubmitter":{"_idRow":1686749,"_sName":"lintu!"},
 "_aGame":{"_idRow":22152,"_sName":"Mario Kart World"},"_aCategory":{"_idRow":38106,"_sName":"Other/Misc"}})";

} // namespace

TEST_CASE("Md5 matches RFC 1321's test suite") {
    auto md5 = [](const std::string &s) {
        system::Md5 m;
        m.Update(s.data(), s.size());
        return m.FinalHex();
    };
    CHECK(md5("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(md5("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(md5("message digest") == "f96b697d7cb7938d525a2f31aaf161d0");
    CHECK(md5("12345678901234567890123456789012345678901234567890123456789012345678901234567890") == "57edf4a22be3c955ac49da2e2107b67a");
    const fs::path dir = Fresh("md5");
    Write(dir / "f.txt", "abc");
    CHECK(system::Md5File(dir / "f.txt") == "900150983cd24fb0d6963f7d28e17f72");
}

TEST_CASE("A mod archive's mods are the folders with a marker at their top") {
    SUBCASE("at the archive's top") {
        const ArchiveLook look = LookAtArchive({Entry("romfs/a.bin"), Entry("romfs/sub/plugin/x.dll"), Entry("readme.txt")}, kMarkers);
        REQUIRE(look.roots.size() == 1);
        CHECK(look.roots[0] == "");
        CHECK(look.files == 3);
    }
    SUBCASE("under folders, the shallowest; macOS' and dot folders skipped") {
        const ArchiveLook look = LookAtArchive({Entry("My Mod/", true), Entry("My Mod/plugin/a.dll"), Entry("My Mod/romfs/plugin/b"),
                                                Entry("__MACOSX/My Mod/plugin/._a.dll"), Entry(".hidden/romfs/x")},
                                               kMarkers);
        REQUIRE(look.roots.size() == 1);
        CHECK(look.roots[0] == "My Mod/");
    }
    SUBCASE("options: one mod each") {
        const ArchiveLook look = LookAtArchive({Entry("Mod/Light/romfs/a"), Entry("Mod/Strong/romfs/a"), Entry("Mod/Strong/ROMFS/b")}, kMarkers);
        CHECK(look.roots == std::vector<std::string>{"Mod/Light/", "Mod/Strong/"});
    }
    SUBCASE("a file marker") {
        const ArchiveLook look = LookAtArchive({Entry("x/mod.json"), Entry("x/data.bin")}, kMarkers);
        CHECK(look.roots == std::vector<std::string>{"x/"});
    }
    SUBCASE("nothing that is a mod") { CHECK(LookAtArchive({Entry("a/b.txt")}, kMarkers).roots.empty()); }
    SUBCASE("an entry that would land outside, or a link") {
        CHECK(LookAtArchive({Entry("romfs/../../evil.dll")}, kMarkers).unsafe == "romfs/../../evil.dll");
        CHECK_FALSE(LookAtArchive({Entry("/abs/romfs/x")}, kMarkers).unsafe.empty());
        CHECK_FALSE(LookAtArchive({Entry("C:/romfs/x")}, kMarkers).unsafe.empty());
        CHECK_FALSE(LookAtArchive({Entry("romfs/con. ")}, kMarkers).unsafe.empty());
        system::ArchiveEntry link = Entry("romfs/link");
        link.link = true;
        CHECK(LookAtArchive({link}, kMarkers).unsafe == "romfs/link");
        CHECK(LookAtArchive({Entry("romfs/./a.bin")}, kMarkers).unsafe.empty());
    }
    SUBCASE("too big") {
        system::ArchiveEntry big = Entry("romfs/a");
        big.size = kMaxModBytes + 1;
        CHECK(LookAtArchive({big}, kMarkers).TooBig());
    }
}

TEST_CASE("A mod's folder name keeps what every recomp reads") {
    CHECK(CleanFolderName("My Mod") == "My Mod");
    CHECK(CleanFolderName("a,b/c\\d:e") == "a_b_c_d_e");
    CHECK(CleanFolderName("  ..evil..  ") == "evil");
    CHECK(CleanFolderName("Mario (v1.2)") == "Mario _v1_2");
    CHECK(CleanFolderName("///") == "");
    CHECK(CleanFolderName(std::string(100, 'a')).size() == 63);
    CHECK(RootName("Mod/Light/", "x.zip") == "Light");
    CHECK(RootName("", fs::path("dir") / "Cool Mod.zip") == "Cool Mod");
}

TEST_CASE("A zip is installed into a folder of its own") {
    const fs::path dir = Fresh("unzip");
    ArchiveInstaller installer(Spec(dir));
    const std::atomic<bool> cancel{false};

    SUBCASE("the mod's folder, from under the archive's own folder") {
        MakeZip(dir / "pack.zip", {{"Cool Mod/plugin/cool.dll", "dll"}, {"Cool Mod/readme.txt", "hi"}, {"other.txt", "x"}});
        double last = 0;
        const InstallOutcome out = installer.Install(dir / "pack.zip", {}, [&](double f) { last = f; }, cancel);
        REQUIRE(out.ok);
        CHECK(out.folder == "Cool Mod");
        CHECK(Read(dir / "mods" / "Cool Mod" / "plugin" / "cool.dll") == "dll");
        CHECK(fs::exists(dir / "mods" / "Cool Mod" / "readme.txt"));
        CHECK_FALSE(fs::exists(dir / "mods" / "Cool Mod" / "other.txt"));
        CHECK_FALSE(fs::exists(dir / "mods" / "other.txt"));
        CHECK(last > 0.99);
        // nothing left of the unpacking
        for (const auto &e : fs::directory_iterator(dir / "mods")) CHECK(e.path().filename().string().front() != '.');

        SUBCASE("again: there already, unless replaced") {
            const InstallOutcome again = installer.Install(dir / "pack.zip", {}, {}, cancel);
            CHECK(again.error == "exists");
            InstallOptions replace;
            replace.replace = true;
            CHECK(installer.Install(dir / "pack.zip", replace, {}, cancel).ok);
        }
    }
    SUBCASE("a mod at the archive's top is named after the archive, or as asked") {
        MakeZip(dir / "Neat Thing.zip", {{"romfs/a.bin", "a"}});
        CHECK(installer.Install(dir / "Neat Thing.zip", {}, {}, cancel).folder == "Neat Thing");
        InstallOptions named;
        named.name = "From GameBanana: Neat!";
        CHECK(installer.Install(dir / "Neat Thing.zip", named, {}, cancel).folder == "From GameBanana_ Neat");
        CHECK(fs::exists(dir / "mods" / "From GameBanana_ Neat" / "romfs" / "a.bin"));
    }
    SUBCASE("zip slip: nothing is written") {
        MakeZip(dir / "evil.zip", {{"romfs/ok.bin", "a"}, {"../../evil.txt", "boom"}});
        const InstallOutcome out = installer.Install(dir / "evil.zip", {}, {}, cancel);
        CHECK(out.error == "unsafe");
        CHECK_FALSE(fs::exists(dir.parent_path() / "evil.txt"));
        CHECK_FALSE(fs::exists(dir / "mods" / "evil"));
    }
    SUBCASE("options: asked which, then the one picked") {
        MakeZip(dir / "opts.zip", {{"Perf/Light/romfs/a", "l"}, {"Perf/Strong/romfs/a", "s"}});
        const InstallOutcome out = installer.Install(dir / "opts.zip", {}, {}, cancel);
        CHECK(out.error == "variants");
        REQUIRE(out.variants == std::vector<std::string>{"Perf/Light/", "Perf/Strong/"});
        InstallOptions pick;
        pick.variant = out.variants[1];
        const InstallOutcome picked = installer.Install(dir / "opts.zip", pick, {}, cancel);
        REQUIRE(picked.ok);
        CHECK(picked.folder == "Strong");
        CHECK(Read(dir / "mods" / "Strong" / "romfs" / "a") == "s");
    }
    SUBCASE("never Infinity's online mod's folder") {
        fs::create_directories(dir / "mods" / "testmp");
        Write(dir / "mods" / "testmp" / "mod.json", R"({"version":"1"})");
        MakeZip(dir / "TestMP.zip", {{"plugin/x.dll", "x"}});
        InstallOptions replace;
        replace.replace = true;
        CHECK(installer.Install(dir / "TestMP.zip", replace, {}, cancel).error == "ours");
        CHECK(Read(dir / "mods" / "testmp" / "mod.json") == R"({"version":"1"})");
    }
    SUBCASE("not a mod, not a zip") {
        MakeZip(dir / "docs.zip", {{"docs/readme.txt", "x"}});
        CHECK(installer.Install(dir / "docs.zip", {}, {}, cancel).error == "not-a-mod");
        Write(dir / "fake.zip", "not a zip");
        CHECK(installer.Install(dir / "fake.zip", {}, {}, cancel).error == "not-a-zip");
    }
}

TEST_CASE("RAR and 7z mods install like ZIPs, their marker folders spelled as the recomps read them") {
    const fs::path dir = Fresh("rar-7z");
    ArchiveInstaller installer(Spec(dir));
    const std::atomic<bool> cancel{false};
    CHECK(installer.Formats() == std::vector<std::string>{"zip", "rar", "7z"});
    const std::string unicode = "\xC3\x9Cn\xC3\xAF" "c\xC3\xB6" "d\xC3\xA9 \xC3\xB1" "ame.txt";

    SUBCASE("RAR 5, named .zip as GameBanana sometimes serves it") {
        const InstallOutcome out = installer.Install(fixtures::Put(fixtures::kModRar, dir / "Cool.zip"), {}, {}, cancel);
        REQUIRE_MESSAGE(out.ok, (out.error + " " + out.detail));
        CHECK(out.folder == "Cool Mod");
        const fs::path mod = dir / "mods" / "Cool Mod";
        std::set<std::string> top;
        for (const auto &e : fs::directory_iterator(mod)) top.insert(platform::ToUtf8(e.path().filename()));
        CHECK(top == std::set<std::string>{"romfs", "readme.txt", unicode}); // "Romfs" in the archive
        CHECK(Read(mod / "romfs" / "data.bin").starts_with("romfs data"));
    }
    SUBCASE("7z") {
        InstallOptions named;
        named.name = "Seven";
        const InstallOutcome out = installer.Install(fixtures::Put(fixtures::kMod7z, dir / "seven.7z"), named, {}, cancel);
        REQUIRE_MESSAGE(out.ok, (out.error + " " + out.detail));
        CHECK(Read(dir / "mods" / "Seven" / "romfs" / "data.bin").starts_with("romfs data"));
        CHECK(Read(dir / "mods" / "Seven" / platform::FromUtf8(unicode)) == "unicode");
    }
    SUBCASE("a password, one volume of several, a damaged archive, a link out") {
        CHECK(installer.Install(fixtures::Put(fixtures::kLockedRar, dir / "locked.rar"), {}, {}, cancel).error == "encrypted");
        CHECK(installer.Install(fixtures::Put(fixtures::kLockedZip, dir / "locked.zip"), {}, {}, cancel).error == "encrypted");
        CHECK(installer.Install(fixtures::Put(fixtures::kSplitRar, dir / "split.part1.rar"), {}, {}, cancel).error == "volumes");
        const auto half = std::span(fixtures::kMod7z).first(sizeof fixtures::kMod7z / 2);
        CHECK(installer.Install(fixtures::Put(half, dir / "half.7z"), {}, {}, cancel).error == "damaged");
        CHECK(installer.Install(fixtures::Put(fixtures::kLinkOutZip, dir / "link.zip"), {}, {}, cancel).error == "unsafe");
        CHECK_FALSE(fs::exists(dir / "mods")); // each refused before anything was written
    }
}

TEST_CASE("The installed mods: listed, switched on and off in the recomp's list, removed") {
    const fs::path dir = Fresh("store");
    Write(dir / "mods" / "testmp" / "mod.json", R"({"name":"Whatever","version":"2.0.15"})");
    Write(dir / "mods" / "Alpha" / "romfs" / "a.bin", "a");
    Write(dir / "mods" / "Alpha" / "mod.json", R"({"title":"Alpha Mod","version":"1.1","authors":["A","B"]})");
    Write(dir / "mods" / "beta" / "plugin" / "b.dll", "b");
    fs::create_directories(dir / "mods" / ".merged");
    Write(dir / "game.ini", "[graphics]\nfps = 60\n[launcher]\nMODS = beta , gone\n");
    FolderModStore store(Spec(dir));

    std::vector<InstalledMod> mods = store.List();
    REQUIRE(mods.size() == 3);
    CHECK(mods[0].folder == "testmp");
    CHECK(mods[0].ours);
    CHECK(mods[0].name == "TestMP");
    CHECK(mods[0].enabled);
    CHECK(mods[1].folder == "Alpha");
    CHECK(mods[1].name == "Alpha Mod");
    CHECK(mods[1].author == "A, B");
    CHECK(mods[1].parts == std::vector<std::string>{"mod.json", "romfs"});
    CHECK_FALSE(mods[1].enabled);
    CHECK(mods[2].folder == "beta");
    CHECK(mods[2].enabled);

    std::string error;
    REQUIRE(store.SetEnabled("Alpha", true, &error));
    CHECK(Read(dir / "game.ini") == "[graphics]\nfps = 60\n[launcher]\nMODS = beta,gone,Alpha\n");
    REQUIRE(store.SetEnabled("beta", false, &error));
    CHECK(Read(dir / "game.ini") == "[graphics]\nfps = 60\n[launcher]\nMODS = gone,Alpha\n");
    CHECK_FALSE(store.SetEnabled("testmp", false, &error));
    CHECK(error == "ours");
    CHECK_FALSE(store.SetEnabled("../outside", true, &error));
    CHECK(error == "unknown");

    CHECK_FALSE(store.Remove("testmp", &error));
    CHECK(fs::exists(dir / "mods" / "testmp"));
    CHECK_FALSE(store.Remove("..", &error));
    CHECK_FALSE(store.Remove(".merged", &error));
    REQUIRE(store.Remove("Alpha", &error));
    CHECK_FALSE(fs::exists(dir / "mods" / "Alpha"));
    CHECK(Read(dir / "game.ini") == "[graphics]\nfps = 60\n[launcher]\nMODS = gone\n");

    SUBCASE("a list made where there was none") {
        fs::remove(dir / "game.ini");
        REQUIRE(store.SetEnabled("beta", true, &error));
        CHECK(Read(dir / "game.ini") == "[launcher]\nmods = beta\n");
    }
    SUBCASE("a list at the file's top, before any section (Mario Tennis Fever's mtf.ini)") {
        Write(dir / "game.ini", "MODS = gone\n[graphics]\nfps = 60\n");
        ModStoreSpec spec = Spec(dir);
        spec.list.section.clear();
        spec.list.key = "MODS";
        FolderModStore top(spec);
        REQUIRE(top.SetEnabled("beta", true, &error));
        CHECK(Read(dir / "game.ini") == "MODS = gone,beta\n[graphics]\nfps = 60\n");
        bool beta = false;
        for (const InstalledMod &m : top.List()) beta |= m.folder == "beta" && m.enabled;
        CHECK(beta);
    }
    SUBCASE("a recomp without a list loads every folder") {
        ModStoreSpec spec = Spec(dir);
        spec.list_file.clear();
        FolderModStore all(spec);
        CHECK_FALSE(all.CanSwitch());
        for (const InstalledMod &m : all.List()) CHECK(m.enabled);
    }
}

TEST_CASE("A mod's site details are kept in its folder as mkw-recomp reads them") {
    ModOrigin o;
    o.id = 738144, o.name = "Performance \"Mod\"", o.author = "lintu!", o.url = "https://gamebanana.com/mods/738144";
    o.file_id = 1882164, o.file_size = 2379213, o.likes = 13, o.installed = 1700000000;
    const std::string text = WriteOrigin(o);
    CHECK(text.find("\"source\": \"gamebanana\"") != std::string::npos);
    const auto back = ReadOrigin(text);
    REQUIRE(back);
    CHECK(back->name == o.name);
    CHECK(back->id == 738144);
    CHECK(back->file_size == 2379213);
    CHECK(back->likes == 13);
    CHECK(back->downloads == -1);
    CHECK(back->installed == 1700000000);
    CHECK_FALSE(ReadOrigin(R"({"source":"elsewhere"})"));

    const fs::path dir = Fresh("origin");
    Write(dir / "mods" / "perf" / "romfs" / "a", "a");
    Write(dir / "mods" / "perf" / ".gamebanana" / "info.json", text);
    const auto mods = FolderModStore(Spec(dir)).List();
    REQUIRE(mods.size() == 1);
    CHECK(mods[0].name == o.name);
    CHECK(mods[0].origin->url == o.url);
}

TEST_CASE("A recomp's own mod tool's lines") {
    InstallOutcome out;
    CHECK_FALSE(ApplyImporterLine("copying romfs", out));
    CHECK(ApplyImporterLine("done My Cool Mod romfs=12 exefs=0", out));
    CHECK(out.ok);
    CHECK(out.folder == "My Cool Mod");
    CHECK(ApplyImporterLine("error variants Light\tStrong", out));
    CHECK_FALSE(out.ok);
    CHECK(out.error == "variants");
    CHECK(out.variants == std::vector<std::string>{"Light", "Strong"});
    CHECK(ApplyImporterLine("error layout no romfs/ inside", out));
    CHECK(out.error == "not-a-mod");
    CHECK(ApplyImporterLine("error name Foo already imported", out));
    CHECK(out.error == "exists");
    CHECK(ApplyImporterLine("error romfs x is not the game's RomFS", out));
    CHECK(out.error == "importer");
}

TEST_CASE("A recomp's own mod tool is started with the archive and the values it needs") {
    const fs::path install = Fresh("importer");
    Write(install / "setup" / "python" / "python.exe", "");
    Write(install / "recompdata" / "game.ini", "romfs = D:/copies/game.nup\n");
    games::ModImporter importer;
    importer.program = {"missing/python", "setup/python/python.exe"};
    importer.args = {"-I", "{install}/tool.py", "--game", "{data}", "--romfs", "{romfs}", "--exefs", "{exefs}", "--zip", "{archive}"};
    importer.name_args = {"--name", "{name}"};
    importer.variant_args = {"--variant", "{variant}"};
    importer.values = {{"romfs", "{data}/game.ini", "ROMFS", "{data}/romfs"}, {"exefs", "{data}/game.ini", "exefs", "{data}/exefs"}};
    struct NoProcesses final : system::IProcessLauncher {
        std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler, std::string *) override { return nullptr; }
    } processes;
    ImporterInstaller tool(importer, games::Placeholders(install), Spec(install), processes);
    const auto spec = tool.Command(install / "a.zip", "Mod", "");
    REQUIRE(spec);
    CHECK(fs::path(spec->program) == install / "setup" / "python" / "python.exe");
    REQUIRE(spec->args.size() == 12);
    CHECK(spec->args[5] == "D:/copies/game.nup");
    CHECK(fs::path(spec->args[7]) == install / "recompdata" / "exefs");
    CHECK(spec->args[10] == "--name");
    CHECK(spec->args[11] == "Mod");
    CHECK(tool.Formats() == std::vector<std::string>{"zip"});

    SUBCASE("a RAR or 7z unpacked here, the tool given the folder") {
        importer.args.resize(8);
        importer.archive_args = {"--zip", "{archive}"};
        importer.folder_args = {"--folder", "{folder}"};
        importer.formats = {"zip", "7z"};
        ImporterInstaller unpacking(importer, games::Placeholders(install), Spec(install), processes);
        CHECK(unpacking.Formats() == std::vector<std::string>{"zip", "7z", "rar"});
        const auto zip = unpacking.Command(install / "a.zip", "Mod", "");
        REQUIRE(zip);
        CHECK(zip->args[8] == "--zip");
        CHECK(fs::path(zip->args[9]) == install / "a.zip");
        const auto folder = unpacking.Command(install / "a.rar", "Mod", "", install / "unpacked");
        REQUIRE(folder);
        CHECK(folder->args[8] == "--folder");
        CHECK(fs::path(folder->args[9]) == install / "unpacked");
        CHECK(folder->args[10] == "--name");
        // no tool to run: the RAR is unpacked, then the run fails, and nothing of the unpacking stays
        const std::atomic<bool> cancel{false};
        const InstallOutcome out = unpacking.Install(fixtures::Put(fixtures::kModRar, install / "mod.rar"), {}, {}, cancel);
        CHECK(out.error == "importer");
        for (const auto &e : fs::directory_iterator(install / "mods")) CHECK(platform::ToUtf8(e.path().filename()).front() != '.');
        CHECK(unpacking.Install(fixtures::Put(fixtures::kLockedRar, install / "locked.rar"), {}, {}, cancel).error == "encrypted");
    }
}

TEST_CASE("A game's mods are described in its infinity.json") {
    const char *profile = R"({"id":"g","name":"G","repo":"a/b",
      "mods":{"gamebanana":22152,"markers":["romfs","plugin"],"list":{"file":"{data}/g.ini","section":"launcher","key":"mods"},
              "importer":{"program":["py.exe"],"args":["-I"],"archive_args":["{archive}"],"folder_args":["--folder","{folder}"],"formats":["zip","7z"],
                          "values":[{"name":"romfs","file":"{data}/g.ini","key":"romfs","otherwise":"{data}/romfs"}]}}})";
    std::string error;
    const auto p = games::ParseInfinityProfile(profile, &error);
    REQUIRE(p);
    REQUIRE(p->mods);
    CHECK(p->mods->gamebanana == 22152);
    CHECK(p->mods->markers == std::vector<std::string>{"romfs", "plugin"});
    CHECK(p->mods->list.file == "{data}/g.ini");
    CHECK(p->mods->list.key == "mods");
    CHECK(p->mods->list.style == games::ModListStyle::Value);
    CHECK_FALSE(p->mods->list.toml);
    REQUIRE(p->mods->importer);
    CHECK(p->mods->importer->formats == std::vector<std::string>{"zip", "7z"});
    CHECK(p->mods->importer->archive_args == std::vector<std::string>{"{archive}"});
    CHECK(p->mods->importer->folder_args == std::vector<std::string>{"--folder", "{folder}"});
    REQUIRE(p->mods->importer->values.size() == 1);
    CHECK(p->mods->importer->values[0].otherwise == "{data}/romfs");
    const auto none = games::ParseInfinityProfile(R"({"id":"g","name":"G","repo":"a/b"})", &error);
    REQUIRE(none);
    CHECK_FALSE(none->mods);
}

TEST_CASE("GameBanana's lists and pages are read") {
    SUBCASE("a list") {
        ModList list;
        REQUIRE(ParseGameBananaList(kList, list));
        CHECK(list.total == 210);
        CHECK(list.per_page == 20);
        CHECK(list.Pages() == 11);
        REQUIRE(list.cards.size() == 2); // the Sound is not a mod
        const ModCard &c = list.cards[0];
        CHECK(c.id == 738144);
        CHECK(c.name == "Performance Mod");
        CHECK(c.author == "lintu!");
        CHECK(c.category == "Other/Misc");
        CHECK(c.likes == 13);
        CHECK(c.views == 4318);
        CHECK(c.thumb == "https://images.gamebanana.com/img/ss/mods/220-90_6af0ff5ee0e6c.jpg");
        CHECK_FALSE(c.mature);
        CHECK(list.cards[1].name == "Roy & Co");
        CHECK(list.cards[1].likes == 0);
        CHECK(list.cards[1].thumb.empty());
        CHECK(list.cards[1].mature);
        CHECK_FALSE(ParseGameBananaList("[1,2]", list));
        CHECK_FALSE(ParseGameBananaList("not json", list));
    }
    SUBCASE("a mod's page") {
        ModDetail d;
        std::string error;
        REQUIRE(ParseGameBananaProfile(kProfile, 22152, d, &error));
        CHECK(d.id == 738144);
        CHECK(d.author == "lintu!");
        CHECK(d.version == "1.0.0");
        CHECK(d.license == "CC BY-NC-ND 4.0");
        CHECK(d.category == "Other/Misc");
        CHECK(d.downloads == 11461);
        CHECK(d.text == "This is a mod that fine tunes some settings!\nWhat exactly has been modified?\n• World Density\n• Internal resolution (Light >1080p)");
        REQUIRE(d.shots.size() == 2);
        CHECK(d.shots[0] == "https://images.gamebanana.com/img/ss/mods/530-90_6af0ff5ee0e6c.jpg");
        CHECK(d.shots[1] == "https://images.gamebanana.com/img/ss/mods/6af0ff6534790.jpg");
        REQUIRE(d.files.size() == 1); // a file from elsewhere is never offered
        CHECK(d.files[0].id == 1882164);
        CHECK(d.files[0].name == "mkw_performance_mod_v1.zip");
        CHECK(d.files[0].size == 2379213);
        CHECK(d.files[0].md5 == "02723aa46ef1c0866ccb7864d9043cb3");
        CHECK(d.files[0].clean);
        CHECK(d.files[0].description == "Initial release");
    }
    SUBCASE("another game's mod") {
        ModDetail d;
        std::string error;
        CHECK_FALSE(ParseGameBananaProfile(kProfile, 25232, d, &error));
        CHECK(error == "other-game");
        CHECK_FALSE(ParseGameBananaProfile("{}", 22152, d, &error));
        CHECK(error == "not-found");
    }
    SUBCASE("the addresses asked, and the ones trusted") {
        ModQuery q;
        q.game = 22152;
        q.page = 2;
        CHECK(GameBananaListUrl(q, 20) == "https://gamebanana.com/apiv11/Mod/Index?_aFilters%5BGeneric_Game%5D=22152&_sSort=Generic_MostDownloaded&_nPage=2&_nPerpage=20");
        q.sort = ModSort::Newest;
        CHECK(GameBananaListUrl(q, 20).find("_sSort=Generic_Newest") != std::string::npos);
        q.search = "rainbow road & co";
        CHECK(GameBananaListUrl(q, 20) == "https://gamebanana.com/apiv11/Util/Search/Results?_sModelName=Mod&_sSearchString=rainbow%20road%20%26%20co&_idGameRow=22152&_nPage=2&_nPerpage=20");
        CHECK(GameBananaProfileUrl(7) == "https://gamebanana.com/apiv11/Mod/7/ProfilePage");
        CHECK(GameBananaGameUrl(22152) == "https://gamebanana.com/games/22152");
        CHECK(IsGameBananaUrl(GameBananaGameUrl(22152)));
        CHECK(IsGameBananaUrl("https://gamebanana.com/dl/1"));
        CHECK(IsGameBananaUrl("https://files.gamebanana.com/mods/x.zip"));
        CHECK_FALSE(IsGameBananaUrl("http://gamebanana.com/dl/1"));
        CHECK_FALSE(IsGameBananaUrl("https://gamebanana.com.evil.net/dl/1"));
        CHECK_FALSE(IsGameBananaUrl("https://evilgamebanana.com/dl/1"));
        CHECK_FALSE(IsGameBananaUrl("https://gamebanana.com@evil.net/dl/1"));
    }
    SUBCASE("text") {
        CHECK(PlainText("a&nbsp;&amp;&#39;b&#x41;<br/>c", 0) == "a &'bA\nc");
        CHECK(PlainText("<p>one</p><p>two   three</p>", 0) == "one\ntwo three");
        CHECK(PlainText("abcdefghij", 4) == "abcd…");
        CHECK(LicenseText("Do what you want") == "Do what you want");
        CHECK(LicenseText("") == "-");
    }
}

TEST_CASE("GameBanana is asked on a thread of its own, its answers kept") {
    std::atomic<int> asked{0};
    GameBananaSource source([&](const std::string &url) -> std::optional<std::string> {
        ++asked;
        if (url.find("/ProfilePage") != std::string::npos) return std::string(kProfile);
        return std::string(kList);
    });
    ModQuery q;
    q.game = 22152;
    source.List(q);
    source.Open(22152, 738144);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((source.Listing().state == ModList::State::Loading || source.Detail(738144).state == ModDetail::State::Loading) &&
           std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(source.Listing().state == ModList::State::Ready);
    CHECK(source.Listing().cards.size() == 2);
    CHECK(source.Detail(738144).state == ModDetail::State::Ready);
    CHECK(source.Detail(738144).files.size() == 1);
    source.Open(22152, 738144); // known: not asked again
    source.List(q);             // the same list: from what was kept
    while (source.Listing().state == ModList::State::Loading && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(asked == 2);
}

namespace {

// "Downloads" by writing the bytes it was given.
class BytesDownloader final : public system::IDownloader {
  public:
    std::string bytes;
    int calls = 0;
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &on_progress, const std::atomic<bool> &) override {
        ++calls;
        Write(r.destination, bytes);
        if (on_progress) on_progress({bytes.size(), bytes.size(), 0});
        system::DownloadResult out;
        out.status = r.expected_size && r.expected_size != bytes.size() ? system::DownloadResult::Status::SizeMismatch : system::DownloadResult::Status::Done;
        return out;
    }
};

ModJobSnapshot WaitFor(ModJob &job) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (job.Snapshot().Busy() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return job.Snapshot();
}

} // namespace

TEST_CASE("A mod from a site is downloaded, checked, installed, switched on and remembers where it came from") {
    const fs::path dir = Fresh("job");
    MakeZip(dir / "source.zip", {{"Perf/romfs/a.bin", "a"}});
    BytesDownloader downloader;
    downloader.bytes = Read(dir / "source.zip");
    ModJob job(downloader);
    const ModStoreSpec spec = Spec(dir);
    auto store = std::make_shared<FolderModStore>(spec);

    ModJobRequest request;
    request.label = "Performance Mod";
    request.archive = dir / "downloads" / "perf.zip";
    RemoteArchive remote;
    remote.url = "https://gamebanana.com/dl/1882164";
    remote.size = downloader.bytes.size();
    system::Md5 md5;
    md5.Update(downloader.bytes.data(), downloader.bytes.size());
    remote.md5 = md5.FinalHex();
    request.download = remote;
    request.options.name = "Performance Mod";
    ModOrigin origin;
    origin.id = 738144, origin.name = "Performance Mod";
    request.origin = origin;
    request.installer = std::make_shared<ArchiveInstaller>(spec);
    request.store = store;

    SUBCASE("all well") {
        REQUIRE(job.Start(request));
        const ModJobSnapshot s = WaitFor(job);
        REQUIRE(s.phase == ModJobSnapshot::Phase::Done);
        CHECK(s.outcome.folder == "Performance Mod");
        CHECK(fs::exists(dir / "mods" / "Performance Mod" / "romfs" / "a.bin"));
        CHECK_FALSE(fs::exists(request.archive)); // the download goes once installed
        const auto mods = store->List();
        REQUIRE(mods.size() == 1);
        CHECK(mods[0].enabled);
        REQUIRE(mods[0].origin);
        CHECK(mods[0].origin->id == 738144);
        CHECK(mods[0].origin->installed > 0);
    }
    SUBCASE("a broken download is never installed") {
        request.download->md5 = "00000000000000000000000000000000";
        REQUIRE(job.Start(request));
        const ModJobSnapshot s = WaitFor(job);
        CHECK(s.phase == ModJobSnapshot::Phase::Failed);
        CHECK(s.outcome.error == "checksum");
        CHECK_FALSE(fs::exists(dir / "mods" / "Performance Mod"));
        CHECK_FALSE(fs::exists(request.archive));
    }
    SUBCASE("there already: kept for a retry that replaces it, without downloading it again") {
        fs::create_directories(dir / "mods" / "Performance Mod");
        REQUIRE(job.Start(request));
        CHECK(WaitFor(job).outcome.error == "exists");
        CHECK(fs::exists(request.archive));
        auto retry = job.Last();
        REQUIRE(retry);
        retry->options.replace = true;
        REQUIRE(job.Start(*retry));
        CHECK(WaitFor(job).phase == ModJobSnapshot::Phase::Done);
        CHECK(downloader.calls == 1);
    }
}

TEST_CASE("load_order.txt: a folder per line, '-' off, its comments and order kept; with no file every folder loads") {
    const fs::path dir = Fresh("list-lines");
    games::ModListFile spec;
    spec.style = games::ModListStyle::Lines;
    const fs::path file = dir / "mods" / "load_order.txt";
    const auto list = MakeModList(spec, file);
    REQUIRE(list);
    CHECK_FALSE(list->Enabled());

    SUBCASE("made from every folder, as they loaded") {
        REQUIRE(list->Set("beta", false, {"alpha", "beta", "coop"}));
        CHECK(Read(file) == "alpha\n-beta\ncoop\n");
        CHECK(list->Enabled() == std::vector<std::string>{"alpha", "coop"});
    }
    SUBCASE("the game's own file") {
        const std::string head = "# Mod load order: first line = lowest priority. '-' disables a mod.\r\n";
        Write(file, head + "alpha\r\n - beta\r\n# note\r\ncoop\r\n");
        CHECK(list->Enabled() == std::vector<std::string>{"alpha", "coop"});
        REQUIRE(list->Set("beta", true, {}));
        REQUIRE(list->Set("alpha", false, {}));
        REQUIRE(list->Set("new", true, {}));
        CHECK(Read(file) == head + "-alpha\r\nbeta\r\n# note\r\ncoop\r\nnew\r\n");
        REQUIRE(list->Forget("beta"));
        CHECK(Read(file) == head + "-alpha\r\n# note\r\ncoop\r\nnew\r\n");
        CHECK(list->Enabled() == std::vector<std::string>{"coop", "new"});
    }
}

TEST_CASE("mods.ini: a line per mod, =1 on and =0 off; a mod not there is off") {
    const fs::path dir = Fresh("list-per-mod");
    games::ModListFile spec;
    spec.style = games::ModListStyle::PerMod;
    const fs::path file = dir / "mods" / "mods.ini";
    const auto list = MakeModList(spec, file);
    REQUIRE(list);
    CHECK(list->Enabled() == std::vector<std::string>{});
    REQUIRE(list->Set("Test Livery", true, {"Test Livery"}));
    CHECK(Read(file) == "Test Livery=1\n"); // as MK8-online's own launcher writes it
    Write(file, "A=1\n# mine\nB=0\nTest Livery=1\n");
    CHECK(list->Enabled() == std::vector<std::string>{"A", "Test Livery"});
    REQUIRE(list->Set("B", true, {}));
    REQUIRE(list->Set("A", false, {}));
    CHECK(Read(file) == "A=0\n# mine\nB=1\nTest Livery=1\n");
    REQUIRE(list->Forget("Test Livery"));
    CHECK(Read(file) == "A=0\n# mine\nB=1\n");
}

TEST_CASE("ge.toml: the mods value of a TOML file; naming none loads every mod, \"none\" no mod") {
    const fs::path dir = Fresh("list-toml");
    const fs::path file = dir / "ge.toml";
    const std::string top = "# GoldenEye 007 PC settings.\nfullscreen = false\ngpu_plugin = \"xenos\" # the renderer\n";
    const std::string table = "\n[net]\nport = 1\n";
    Write(file, top + table);
    games::ModListFile spec;
    spec.key = "mods";
    spec.toml = true;
    spec.empty_loads_all = true;
    spec.none = "none";
    const auto list = MakeModList(spec, file);
    REQUIRE(list);
    CHECK_FALSE(list->Enabled());
    REQUIRE(list->Set("extra", false, {"extra", "spyagentmp"}));
    CHECK(Read(file) == top + "mods = \"spyagentmp\"\n" + table);
    CHECK(list->Enabled() == std::vector<std::string>{"spyagentmp"});
    REQUIRE(list->Set("spyagentmp", false, {}));
    CHECK(Read(file) == top + "mods = \"none\"\n" + table);
    CHECK(list->Enabled() == std::vector<std::string>{});
    REQUIRE(list->Set("extra", true, {}));
    REQUIRE(list->Set("spyagentmp", true, {}));
    CHECK(Read(file) == top + "mods = \"extra,spyagentmp\"\n" + table);
    REQUIRE(list->Forget("extra"));
    CHECK(list->Enabled() == std::vector<std::string>{"spyagentmp"});
    CHECK_FALSE(MakeModList(spec, {}));
}

TEST_CASE("Every mod but ours switched on or off at once, in one change of each recomp's list") {
    const fs::path dir = Fresh("store-all");
    Write(dir / "mods" / "testmp" / "mod.json", "{}");
    Write(dir / "mods" / "Alpha" / "romfs" / "a.bin", "a");
    Write(dir / "mods" / "beta" / "plugin" / "b.dll", "b");
    std::string error;
    const auto states = [](const FolderModStore &store) {
        std::string out;
        for (const InstalledMod &m : store.List()) out += m.folder + (m.enabled ? "+ " : "- ");
        return out;
    };

    SUBCASE("a value (mods = a, b): the ones on keep their place, the others go last; ours stays") {
        Write(dir / "game.ini", "[launcher]\nmods = beta, testmp\n");
        FolderModStore store(Spec(dir));
        REQUIRE(store.SetAllEnabled(true, &error));
        CHECK(Read(dir / "game.ini") == "[launcher]\nmods = beta,testmp,Alpha\n");
        CHECK(states(store) == "testmp+ Alpha+ beta+ ");
        REQUIRE(store.SetAllEnabled(false, &error));
        CHECK(Read(dir / "game.ini") == "[launcher]\nmods = testmp\n");
        CHECK(states(store) == "testmp+ Alpha- beta- ");
    }
    SUBCASE("a TOML value that loads every mod when it names none") {
        ModStoreSpec spec = Spec(dir);
        spec.list_file = dir / "ge.toml";
        spec.list.section.clear();
        spec.list.toml = true;
        spec.list.empty_loads_all = true;
        spec.list.none = "none";
        Write(spec.list_file, "fullscreen = false\n");
        FolderModStore store(spec);
        REQUIRE(store.SetAllEnabled(true, &error)); // every one loads already: nothing written
        CHECK(Read(spec.list_file) == "fullscreen = false\n");
        REQUIRE(store.SetAllEnabled(false, &error));
        CHECK(Read(spec.list_file) == "fullscreen = false\nmods = \"testmp\"\n");
        CHECK(states(store) == "testmp+ Alpha- beta- ");
    }
    SUBCASE("load_order.txt: made from every folder where there was none, '-' for each one off") {
        ModStoreSpec spec = Spec(dir);
        spec.list.style = games::ModListStyle::Lines;
        spec.list_file = dir / "mods" / "load_order.txt";
        FolderModStore store(spec);
        REQUIRE(store.SetAllEnabled(false, &error));
        CHECK(Read(spec.list_file) == "-Alpha\n-beta\ntestmp\n");
        REQUIRE(store.SetAllEnabled(true, &error));
        CHECK(Read(spec.list_file) == "Alpha\nbeta\ntestmp\n");
    }
    SUBCASE("mods.ini: a line per mod, its comments kept, ours never written") {
        ModStoreSpec spec = Spec(dir);
        spec.list.style = games::ModListStyle::PerMod;
        spec.list_file = dir / "mods" / "mods.ini";
        Write(spec.list_file, "beta=0\n# mine\n");
        FolderModStore store(spec);
        REQUIRE(store.SetAllEnabled(true, &error));
        CHECK(Read(spec.list_file) == "beta=1\n# mine\nAlpha=1\n");
        REQUIRE(store.SetAllEnabled(false, &error));
        CHECK(Read(spec.list_file) == "beta=0\n# mine\nAlpha=0\n");
    }
    SUBCASE("a recomp without a list: nothing to switch") {
        ModStoreSpec spec = Spec(dir);
        spec.list_file.clear();
        FolderModStore store(spec);
        CHECK_FALSE(store.SetAllEnabled(false, &error));
        CHECK(error == "unknown");
    }
}

TEST_CASE("The new games' mods: their folder and their list, for an install and with the player's own folder") {
    const games::BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const games::GameDescriptor *mk8 = catalog.Find("mk8");
    const games::GameDescriptor *dread = catalog.Find("dread");
    const games::GameDescriptor *ge = catalog.Find("goldeneye");
    REQUIRE(mk8);
    REQUIRE(dread);
    REQUIRE(ge);
    REQUIRE(mk8->infinity.mods);
    REQUIRE(dread->infinity.mods);
    REQUIRE(ge->infinity.mods);
    CHECK(mk8->infinity.ModsDir() == "{data}/user-no-mii/mods");
    CHECK(mk8->infinity.mods->list.style == games::ModListStyle::PerMod);
    CHECK(dread->infinity.ModsDir() == "{install}/Metroid Dread_data/mods");
    CHECK(dread->infinity.mods->list.style == games::ModListStyle::Lines);
    CHECK(ge->infinity.ModsDir() == "{install}/resources/mods");
    CHECK(ge->infinity.mods->list.style == games::ModListStyle::Value);
    CHECK(ge->infinity.mods->list.toml);
    CHECK(ge->infinity.mods->list.key == "mods");
    CHECK(ge->infinity.mods->list.empty_loads_all);
    CHECK(ge->infinity.mods->list.none == "none");

    const fs::path dir = Fresh("mods-dir");
    const games::InstallFacts facts = games::InspectInstall(*mk8, dir);
    CHECK(facts.ModsDir().lexically_normal() == (dir / "recompdata" / "user-no-mii" / "mods").lexically_normal());
    CHECK(ModListPath(facts).lexically_normal() == (dir / "recompdata" / "user-no-mii" / "mods" / "mods.ini").lexically_normal());
    games::RecompPaths own;
    own.mods = dir / "elsewhere";
    const games::InstallFacts moved = games::InspectInstall(*mk8, dir, own);
    CHECK(moved.ModsDir().lexically_normal() == own.mods.lexically_normal());
    CHECK(ModListPath(moved).lexically_normal() == (own.mods / "mods.ini").lexically_normal());
    const games::InstallFacts dread_facts = games::InspectInstall(*dread, dir);
    CHECK(ModListPath(dread_facts).lexically_normal() == (dir / "Metroid Dread_data" / "mods" / "load_order.txt").lexically_normal());
}

TEST_CASE("A file an update of a mod keeps, as a mod.json's \"keep\" says") {
    CHECK(KeptByMod({"*.log"}, "logs/metroidcoop.LOG"));
    CHECK(KeptByMod({"settings.ini"}, "settings.ini"));
    CHECK(KeptByMod({"seen_this_run.txt"}, "sub/seen_this_run.txt")); // a name: anywhere in the folder
    CHECK_FALSE(KeptByMod({"settings.ini", "*.log"}, "plugin/coop.dll"));
    CHECK(KeptByMod({"profile/*.ini"}, "profile\\online.ini"));         // a path: from the folder's top
    CHECK_FALSE(KeptByMod({"profile/*.ini"}, "online.ini"));
    CHECK(KeptByMod({"beholder.ke?"}, "beholder.key"));
}

TEST_CASE("The online mod: from a zip of its folder or one holding <id>/; an update keeps what the mod keeps") {
    const fs::path dir = Fresh("online-mod");
    const std::atomic<bool> cancel{false};
    std::string error;
    SUBCASE("a zip holding <id>/ (SpyAgentMP's)") {
        MakeZip(dir / "spy.zip", {{"spyagentmp/mod.json", "{}"}, {"spyagentmp/plugin/spy.dll", "dll"}});
        REQUIRE(InstallModFolder(dir / "spy.zip", dir / "mods", "spyagentmp", {}, cancel, &error));
        CHECK(Read(dir / "mods" / "spyagentmp" / "plugin" / "spy.dll") == "dll");
        CHECK_FALSE(fs::exists(dir / "mods" / "spyagentmp" / "spyagentmp"));
    }
    SUBCASE("a zip that is the folder (BountyHunterMP's), over an older copy") {
        const fs::path coop = dir / "mods" / "coop";
        Write(coop / "mod.json", R"({"version":"0.2.0-rc.5","keep":["settings.ini","*.log","seen_this_run.txt"]})");
        Write(coop / "settings.ini", "beholder_url=mine\n");
        Write(coop / "metroidcoop.log", "old log");
        Write(coop / "seen_this_run.txt", "seen");
        Write(coop / "plugin" / "coop.dll", "rc5");
        Write(coop / "plugin" / "gone.dll", "stale");
        Write(coop / "profile" / "online.ini", "server=mine");
        MakeZip(dir / "coop.zip", {{"mod.json", R"({"version":"0.2.0-rc.6","keep":["settings.ini","*.log","beholder.key"]})"},
                                   {"plugin/coop.dll", "rc6"}, {"impl/dread_coop_impl.dll", "impl"}, {"settings.ini", "defaults"}});
        REQUIRE(InstallModFolder(dir / "coop.zip", dir / "mods", "coop", {"profile/online.ini"}, cancel, &error));
        CHECK(Read(coop / "plugin" / "coop.dll") == "rc6");
        CHECK(Read(coop / "impl" / "dread_coop_impl.dll") == "impl");
        CHECK(Read(coop / "settings.ini") == "beholder_url=mine\n"); // the player's, not the zip's
        CHECK(Read(coop / "metroidcoop.log") == "old log");
        CHECK(Read(coop / "seen_this_run.txt") == "seen");         // the old mod.json kept it
        CHECK(Read(coop / "profile" / "online.ini") == "server=mine");
        CHECK(Read(coop / "mod.json").find("rc.6") != std::string::npos);
        CHECK_FALSE(fs::exists(coop / "plugin" / "gone.dll"));
        for (const auto &e : fs::directory_iterator(dir / "mods")) CHECK(e.path().filename().string().front() != '.');
    }
    SUBCASE("not a zip: the old copy stays") {
        Write(dir / "mods" / "coop" / "mod.json", "{}");
        Write(dir / "bad.zip", "nope");
        CHECK_FALSE(InstallModFolder(dir / "bad.zip", dir / "mods", "coop", {}, cancel, &error));
        CHECK_FALSE(error.empty());
        CHECK(Read(dir / "mods" / "coop" / "mod.json") == "{}");
    }
}

TEST_CASE("play: the online mod is put in the recomp's list of mods when the list leaves it out") {
    struct NoChoice final : games::IOnlineChoice {
        games::OnlineEndpoints For(const games::InfinityProfile &) override { return {}; }
    } choice;
    games::GameDescriptor game;
    game.infinity.id = "dread";
    game.infinity.mod.emplace();
    game.infinity.mod->id = "coop";
    game.infinity.mod->name = "BountyHunterMP";
    game.infinity.mod->mods_dir = "{install}/data/mods";
    game.infinity.mods.emplace();
    game.infinity.mods->list.style = games::ModListStyle::Lines;
    game.infinity.mods->list.file = "{mods}/load_order.txt";
    const fs::path dir = Fresh("play-list");
    const fs::path file = dir / "data" / "mods" / "load_order.txt";
    games::InstallFacts facts;
    facts.install = dir;
    facts.game = &game;
    struct NoAccounts final : identity::IAccountStore {
        Read Load(const std::string &, identity::Account *) override { return Read::None; }
        bool Save(const std::string &, const identity::Account &) override { return false; }
        bool Remove(const std::string &, const std::string &) override { return false; }
    } accounts;
    games::ModSettingsPreparation prepare(choice, accounts);

    prepare.BeforePlay(facts, {});
    CHECK_FALSE(fs::exists(file)); // no list: every mod loads
    Write(file, "# mine\nalpha\n-coop\n");
    prepare.BeforePlay(facts, {});
    CHECK(Read(file) == "# mine\nalpha\ncoop\n");

    Write(file, "alpha\n");
    games::LaunchContext offline;
    offline.with_mod = false;
    prepare.BeforePlay(facts, offline);
    CHECK(Read(file) == "alpha\n");
    game.infinity.mod->launch_args = {"--mod", "coop"}; // started by its own arguments: the list is the player's
    prepare.BeforePlay(facts, {});
    CHECK(Read(file) == "alpha\n");
}

TEST_CASE("A JSON list of mods: what is on, the order and the origins in it, every other key kept") {
    const fs::path dir = Fresh("json-list");
    ModStoreSpec spec;
    spec.mods_dir = dir / "mods", spec.list_file = spec.mods_dir / "mods.json", spec.list_copy = spec.mods_dir / "mods.json.bak";
    spec.list.style = games::ModListStyle::Json, spec.list.key = "mods", spec.list.order = "order";
    spec.list.origin = {{"id", "gamebanana"}, {"file_id", "file_id"}, {"name", "title"}, {"author", "author"}};
    spec.markers = {"fighter", "ui"};
    spec.hidden = {"hdr", "*.hdr-old"}, spec.refused = {"*.nro"};
    spec.changed_file = dir / "dump" / "mods" / "apply_pending";
    for (const char *folder : {"Alt", "Music Pack", "Old", "hdr", "Alt.hdr-old", ".cache"}) fs::create_directories(spec.mods_dir / folder / "ui");
    const std::string told = R"({"code_patches":{"a":1},"order":["Music Pack","Alt","Gone"],"mods":{"Alt":{"enabled":true,"title":"Alt Mario","gamebanana":123,"author":"x","md5":"ab"},"Music Pack":{"enabled":true},"Old":{},"hdr":{"enabled":true}},"hdr_only":false})";
    Write(spec.list_file, told);
    const auto said = [&] { return Read(spec.list_file); };
    const auto pending = [&] { return fs::exists(spec.changed_file); };
    const auto find = [](const std::vector<InstalledMod> &mods, const std::string &folder) {
        const auto it = std::find_if(mods.begin(), mods.end(), [&](const InstalledMod &m) { return m.folder == folder; });
        REQUIRE(it != mods.end());
        return *it;
    };
    FolderModStore store(spec);
    auto mods = store.List();
    REQUIRE(mods.size() == 3); // the game's own folders are not shown
    CHECK((find(mods, "Alt").enabled && find(mods, "Alt").name == "Alt Mario" && find(mods, "Alt").author == "x"));
    REQUIRE(find(mods, "Alt").origin);
    CHECK(find(mods, "Alt").origin->url == "https://gamebanana.com/mods/123");
    CHECK((find(mods, "Music Pack").enabled && !find(mods, "Music Pack").origin && !find(mods, "Old").enabled)); // no "enabled": off
    CHECK((said() == told && !pending())); // looking changes nothing

    std::string error;
    CHECK(store.SetEnabled("Old", true, &error));
    CHECK(pending());
    CHECK(*MakeModList(spec.list, spec.list_file)->Enabled() == std::vector<std::string>{"Music Pack", "Alt", "Old", "hdr"}); // last, so that it wins
    for (const char *kept : {"code_patches", "hdr_only", "md5", "Gone"}) CHECK(said().find(kept) != std::string::npos);
    CHECK((said() == Read(spec.list_copy) && !said().starts_with("\xEF\xBB\xBF")));
    fs::remove(spec.changed_file);
    CHECK(store.SetAllEnabled(false, &error));
    CHECK(pending());
    CHECK(*MakeModList(spec.list, spec.list_file)->Enabled() == std::vector<std::string>{"hdr"}); // never the game's own
    CHECK_FALSE(store.SetEnabled("hdr", false, &error));
    CHECK_FALSE(store.Remove("hdr", &error));
    CHECK(fs::exists(spec.mods_dir / "hdr"));

    // a new mod in the folder of another: nothing of that one is left, and nothing of ours is in its folder
    ModOrigin origin;
    origin.id = 77, origin.file_id = 88, origin.name = "Alt Luigi", origin.license = "not asked for";
    CHECK(store.Installed("Alt", &origin, &error));
    CHECK((find(store.List(), "Alt").name == "Alt Luigi" && find(store.List(), "Alt").enabled && find(store.List(), "Alt").origin->file_id == 88));
    CHECK((said().find("md5") == std::string::npos && said().find("not asked for") == std::string::npos));
    CHECK_FALSE(fs::exists(spec.mods_dir / "Alt" / ".gamebanana"));

    fs::remove(spec.changed_file);
    CHECK(store.Remove("Alt", &error));
    CHECK((pending() && said().find("Alt Luigi") == std::string::npos && said().find("\"Alt\"") == std::string::npos));

    // damaged: its copy is read; with both damaged, nothing is written over them
    Write(spec.list_file, "\xEF\xBB\xBF" + said());
    CHECK(store.SetEnabled("Old", true, &error));
    CHECK((find(store.List(), "Old").enabled && said().find("code_patches") != std::string::npos));
    Write(spec.list_file, "{"), Write(spec.list_copy, "{");
    CHECK_FALSE(store.SetEnabled("Old", false, &error));
    CHECK((error == "write" && said() == "{"));
    // none yet: every mod is off, and the first change makes it
    fs::remove(spec.list_file), fs::remove(spec.list_copy);
    CHECK_FALSE(find(store.List(), "Old").enabled);
    CHECK(store.SetEnabled("Old", true, &error));
    CHECK(*MakeModList(spec.list, spec.list_file)->Enabled() == std::vector<std::string>{"Old"});

    // an archive: not into the game's own folder, and not with a file the game needs more for
    const std::atomic<bool> go{false};
    ArchiveInstaller installer(spec);
    MakeZip(dir / "skin.zip", {{"Wrapper/fighter/mario/a.bin", "1"}, {"Wrapper/preview.webp", "2"}});
    InstallOptions options;
    options.name = "hdr";
    CHECK(installer.Install(dir / "skin.zip", options, {}, go).error == "reserved");
    options.name = "Skin";
    CHECK(installer.Install(dir / "skin.zip", options, {}, go).ok);
    CHECK(fs::exists(spec.mods_dir / "Skin" / "fighter" / "mario" / "a.bin"));
    MakeZip(dir / "code.zip", {{"mods/One/ui/a.bin", "1"}, {"mods/Two/ui/a.bin", "1"}, {"plugins/Plugin.NRO", "2"}});
    options.name = "Code";
    const InstallOutcome code = installer.Install(dir / "code.zip", options, {}, go);
    CHECK((code.error == "refused" && code.detail == "plugins/Plugin.NRO" && !fs::exists(spec.mods_dir / "Code")));
}

TEST_CASE("The folders a recomp has the player open, by its actions") {
    std::string error;
    const auto m = games::ParseRecompManifest(R"({"format":1,"name":"G","start":{"program":["g"]},"folders":{"logs":"{install}/build"},
        "actions":[{"id":"logs","label":"Open the logs folder","open":"logs"},{"id":"miis","label":"Import","run":["x"]},{"id":"none","label":"N","open":"nowhere"}]})", &error);
    REQUIRE(m);
    REQUIRE(m->actions.size() == 1);
    CHECK((m->actions[0].open == "logs" && m->actions[0].label == "Open the logs folder"));
}
