#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/system/Runner.h"

namespace infinity::core::system {

// Runs a program as it is: what this OS builds run with.
class NativeRunner final : public IRunner {
  public:
    NativeRunner();
    const RunnerInfo &Info() const override { return info_; }
    bool CanRun(const std::string &executable) const override;
    ProcessSpec Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const override;
    std::string AppData(const std::string &prefix_dir) const override;

  private:
    RunnerInfo info_;
};

// A Windows program through Valve's Proton (or GE-Proton): "proton run <exe>", with a prefix of the game's own.
class ProtonRunner final : public IRunner {
  public:
    ProtonRunner(RunnerInfo info, std::string steam_root);
    const RunnerInfo &Info() const override { return info_; }
    bool CanRun(const std::string &executable) const override;
    ProcessSpec Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const override;
    std::string AppData(const std::string &prefix_dir) const override;

  private:
    RunnerInfo info_;
    std::string steam_root_;
};

// A Windows program through the system's Wine.
class WineRunner final : public IRunner {
  public:
    explicit WineRunner(RunnerInfo info);
    const RunnerInfo &Info() const override { return info_; }
    bool CanRun(const std::string &executable) const override;
    ProcessSpec Wrap(const ProcessSpec &spec, const std::string &prefix_dir) const override;
    std::string AppData(const std::string &prefix_dir) const override;

  private:
    RunnerInfo info_;
};

// Best first: Native, then GE-Proton newest first, then Valve's Proton newest first (Experimental before numbered
// ones), then Wine.
void SortRunners(std::vector<RunnerInfo> &runners);

// Proton's "version" file ("1718294800 proton-9.0-203"): the version part; "" when it holds none.
std::string ParseProtonVersionFile(const std::string &text);

// The Protons in one folder: its subfolders with a "proton" script (a library's steamapps/common, a
// compatibilitytools.d).
std::vector<RunnerInfo> FindProtonsIn(const std::filesystem::path &folder);
// The Protons under one Steam root: steamapps/common/Proton*/ and compatibilitytools.d/*/ with a "proton" script.
std::vector<RunnerInfo> FindProtons(const std::filesystem::path &steam_root);

// What this computer has (ISystemProbe for this OS).
class NativeSystemProbe final : public ISystemProbe {
  public:
    SystemReport Scan() override;
    std::unique_ptr<IRunner> MakeRunner(const RunnerInfo &info) override;

  private:
    std::vector<std::string> steam_roots_;
};

} // namespace infinity::core::system
