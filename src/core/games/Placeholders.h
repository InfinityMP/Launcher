#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace infinity::core::games {

// Recomp Launcher's placeholders, for one install: {install}, {data} = {install}/recompdata, {input:<id>}, and the
// read-only {documents} {local} {config} {appdata} {home}.
class Placeholders {
  public:
    explicit Placeholders(const std::filesystem::path &install);

    Placeholders &Input(const std::string &id, const std::filesystem::path &path);
    Placeholders &Set(const std::string &name, const std::string &value); // any other {name}

    // text with every placeholder it knows replaced; one it does not know stays as written.
    std::string Expand(const std::string &text) const;
    std::vector<std::string> Expand(const std::vector<std::string> &texts) const;
    // a manifest path: expanded, and relative ones taken from {install}.
    std::filesystem::path Path(const std::string &text) const;

    const std::filesystem::path &Install() const { return install_; }
    std::filesystem::path Data() const { return install_ / "recompdata"; }

  private:
    std::filesystem::path install_;
    std::map<std::string, std::string> values_;
};

} // namespace infinity::core::games
