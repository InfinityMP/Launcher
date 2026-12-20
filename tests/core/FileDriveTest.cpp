#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>

#include "core/drive/FileDrive.h"

using namespace infinity::core;
using namespace infinity::core::drive;
namespace fs = std::filesystem;

namespace {

games::ManifestInput Input(std::string id, std::string shared = {}, bool optional = false) {
    games::ManifestInput in;
    in.id = std::move(id);
    in.shared = std::move(shared);
    in.optional = optional;
    in.file = true;
    return in;
}

// Writes what each url holds; a url in `drops` fails once (a dropped connection) before it comes.
class FakeDownloader final : public system::IDownloader {
  public:
    std::map<std::string, std::string> files;
    std::map<std::string, int> drops;
    std::vector<std::string> asked;
    system::DownloadResult Download(const system::DownloadRequest &request, const ProgressHandler &on_progress, const std::atomic<bool> &) override {
        asked.push_back(request.url);
        system::DownloadResult r;
        if (drops[request.url]-- > 0) {
            r.status = system::DownloadResult::Status::Network;
            r.error = "dropped";
            return r;
        }
        const auto it = files.find(request.url);
        if (it == files.end()) {
            r.status = system::DownloadResult::Status::HttpError;
            r.http_status = 404;
            return r;
        }
        CHECK(request.allow_http);
        fs::create_directories(request.destination.parent_path());
        std::ofstream(request.destination, std::ios::binary) << it->second;
        if (on_progress) on_progress({it->second.size(), it->second.size(), 1000});
        r.status = system::DownloadResult::Status::Done;
        return r;
    }
};

} // namespace

TEST_CASE("the file drive's address is made whole") {
    CHECK(DriveAddress("192.168.1.5:8080") == "http://192.168.1.5:8080/drive.json");
    CHECK(DriveAddress("http://nas.local/games/") == "http://nas.local/games/drive.json");
    CHECK(DriveAddress("HTTPS://Files.Example.com/my-drive.json") == "https://files.example.com/my-drive.json");
    CHECK(DriveAddress("ftp://nas/drive.json").empty());
    CHECK(DriveAddress("http://user@nas/").empty());
    CHECK(DriveAddress("  ").empty());
}

TEST_CASE("a drive file's address is read from drive.json's own") {
    const std::string base = "http://nas.local:8080/games/drive.json";
    CHECK(ResolveUrl(base, "ssbu/Super Smash Bros.zip") == "http://nas.local:8080/games/ssbu/Super%20Smash%20Bros.zip");
    CHECK(ResolveUrl(base, "/keys/prod.keys") == "http://nas.local:8080/keys/prod.keys");
    CHECK(ResolveUrl(base, "https://cdn.example.com/a.nsp") == "https://cdn.example.com/a.nsp");
    CHECK(ResolveUrl(base, "file:///c:/x").empty());
    CHECK(ResolveUrl(base, "//other.host/x").empty());
    CHECK(ResolveUrl("http://nas", "a.nsp") == "http://nas/a.nsp");
}

TEST_CASE("drive.json lists each game's files by the inputs its setup asks for") {
    const char *text = R"({
      "format": 1,
      "shared": { "switch.prod-keys": "keys/prod.keys" },
      "games": {
        "ssbu": {
          "game": { "url": "ssbu/SSBU.zip", "kind": "archive", "path": "Super Smash Bros", "size": 12 },
          "titlekeys": { "url": "keys/title.keys", "sha256": "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA" },
          "bad": { "url": "x", "kind": "iso" },
          "escape": { "url": "x.zip", "kind": "archive", "path": "../../Windows" }
        },
        "mkw": { "nsp.game": "mkw/base.nsp", "nsp.update": { "url": "mkw/update.nsp", "kind": "nsp" } }
      }
    })";
    std::string error;
    const auto drive = ParseFileDrive(text, "http://nas/drive.json", &error);
    REQUIRE(drive);
    CHECK(drive->shared.at("switch.prod-keys").url == "http://nas/keys/prod.keys");
    const auto &ssbu = drive->games.at("ssbu");
    CHECK(ssbu.size() == 2); // the unknown kind and the path out of its folder are left out
    CHECK(ssbu.at("game").kind == DriveKind::Archive);
    CHECK(ssbu.at("game").name == "SSBU.zip");
    CHECK(ssbu.at("game").path == "Super Smash Bros");
    CHECK(ssbu.at("game").size == 12);
    CHECK(ssbu.at("titlekeys").sha256 == std::string(64, 'a'));
    CHECK(drive->games.at("mkw").at("nsp.update").kind == DriveKind::Nsp);
    CHECK_FALSE(ParseFileDrive("[1]", "http://nas/drive.json", &error));
    CHECK_FALSE(ParseFileDrive(R"({"format": 2})", "http://nas/drive.json", &error));
}

TEST_CASE("the drive covers a game when it has its copy, as it is or as its NSP files") {
    std::string error;
    const auto drive = ParseFileDrive(R"({
      "shared": { "switch.prod-keys": "keys/prod.keys" },
      "games": {
        "ssbu": { "game": { "url": "ssbu.zip", "kind": "archive" }, "titlekeys": "keys/title.keys" },
        "mkw": { "nsp.game": "mkw/base.nsp", "nsp.update": "mkw/update.nsp" },
        "dread": { "prodkeys": "keys/prod.keys" }
      }})", "http://nas/drive.json", &error);
    REQUIRE(drive);
    const std::vector<games::ManifestInput> nsp = {Input("nsp.keys", "switch.prod-keys"), Input("nsp.game"), Input("nsp.update")};

    const DrivePlan ssbu = PlanFromDrive(*drive, "ssbu", {Input("prodkeys", "switch.prod-keys"), Input("titlekeys"), Input("dlc", {}, true)}, nsp);
    REQUIRE(ssbu.Covers());
    CHECK_FALSE(ssbu.nsp);
    CHECK(ssbu.copy->url == "http://nas/ssbu.zip");
    CHECK(ssbu.inputs.size() == 2); // the keys (shared) and title keys; the optional dlc is not on the drive
    CHECK(ssbu.inputs.at("prodkeys").url == "http://nas/keys/prod.keys");

    const DrivePlan mkw = PlanFromDrive(*drive, "mkw", {}, nsp);
    REQUIRE(mkw.Covers());
    CHECK(mkw.nsp);
    CHECK(mkw.copy->url == "http://nas/mkw/base.nsp");
    CHECK(mkw.inputs.at("nsp.keys").url == "http://nas/keys/prod.keys");
    CHECK(mkw.inputs.at("nsp.update").url == "http://nas/mkw/update.nsp");
    // a game whose copy cannot be NSP files is not covered by them
    CHECK_FALSE(PlanFromDrive(*drive, "mkw", {}, {}).Covers());
    // keys alone are not a copy; a game not on it neither
    CHECK_FALSE(PlanFromDrive(*drive, "dread", {Input("prodkeys")}, {}).Covers());
    CHECK_FALSE(PlanFromDrive(*drive, "goldeneye", {}, {}).Covers());
}

TEST_CASE("the drive's files are downloaded, tried again when the connection drops, and not twice") {
    const fs::path folder = fs::temp_directory_path() / "infinity-drive-test";
    fs::remove_all(folder);
    FakeDownloader downloader;
    downloader.files["http://nas/mkw/base.nsp"] = "PFS0 base";
    downloader.files["http://nas/keys/prod.keys"] = "keys";
    downloader.drops["http://nas/mkw/base.nsp"] = 1;
    const std::string drive_json = R"({"shared": {"switch.prod-keys": "keys/prod.keys"}, "games": {"mkw": {"nsp.game": "mkw/base.nsp"}}})";
    FileDriveFetch fetch(downloader, [&](const std::string &url, std::string *error) -> std::optional<std::string> {
        if (url == "http://nas/drive.json") return drive_json;
        *error = "404";
        return std::nullopt;
    });
    DriveRequest request;
    request.game_id = "mkw";
    request.address = "http://nas/drive.json";
    request.nsp_inputs = {Input("nsp.keys", "switch.prod-keys"), Input("nsp.game")};
    request.folder = folder / "mkw";

    REQUIRE(fetch.Fetch(request));
    fetch.Wait();
    DriveSnapshot s = fetch.Snapshot();
    REQUIRE(s.phase == DriveSnapshot::Phase::Ready);
    CHECK(s.nsp);
    CHECK(s.copy == folder / "mkw" / "base.nsp");
    CHECK(s.inputs.at("nsp.keys") == folder / "mkw" / "prod.keys");
    CHECK(fs::exists(s.copy));
    CHECK(downloader.asked.size() == 3); // the game twice (once dropped), the keys

    // the same again: here already
    fetch.Clear();
    REQUIRE(fetch.Fetch(request));
    fetch.Wait();
    CHECK(fetch.Snapshot().phase == DriveSnapshot::Phase::Ready);
    CHECK(downloader.asked.size() == 3);

    // a game the drive does not have; a drive that does not answer
    fetch.Clear();
    request.game_id = "dread";
    REQUIRE(fetch.Fetch(request));
    fetch.Wait();
    CHECK(fetch.Snapshot().phase == DriveSnapshot::Phase::NotFound);
    fetch.Clear();
    request.address = "http://elsewhere/drive.json";
    REQUIRE(fetch.Fetch(request));
    fetch.Wait();
    CHECK(fetch.Snapshot().phase == DriveSnapshot::Phase::NotFound);
    fs::remove_all(folder);
}

TEST_CASE("the drive template lists every game's inputs to fill") {
    DriveTemplateGame ssbu{"ssbu", "Super Smash Bros. Ultimate", {Input("game"), Input("prodkeys", "switch.prod-keys"), Input("titlekeys")}, false};
    ssbu.inputs[0].folder = true, ssbu.inputs[0].file = false;
    const std::string text = DriveTemplate({ssbu, {"mkw", "Mario Kart World", {Input("game")}, true}});
    std::string error;
    const auto back = ParseFileDrive(text, "http://nas/drive.json", &error); // empty addresses are left out
    REQUIRE(back);
    CHECK(text.find("\"titlekeys\"") != std::string::npos);
    CHECK(text.find("\"switch.prod-keys\"") != std::string::npos);
    CHECK(text.find("\"nsp.game\"") != std::string::npos);
    CHECK(text.find("\"archive\"") != std::string::npos);
}
