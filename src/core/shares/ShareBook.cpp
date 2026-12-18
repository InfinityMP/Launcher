#include "core/shares/ShareBook.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

namespace infinity::core::shares {

namespace fs = std::filesystem;

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::string ShareBook::SecretKey(const ShareAddress &a) { return "smb " + a.Key() + " " + Lower(a.domain) + ";" + Lower(a.user); }

std::vector<ShareAddress> ShareBook::Read() {
    std::vector<ShareAddress> out;
    if (file_.empty()) return out;
    std::ifstream in(file_);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // a password a hand-written line carries is never read
        if (auto a = ParseShareAddress(line); a && !a->share.empty()) out.push_back(std::move(*a));
    }
    return out;
}

void ShareBook::Write(const std::vector<ShareAddress> &all) {
    if (file_.empty()) return;
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    std::ofstream out(file_, std::ios::trunc);
    for (const ShareAddress &a : all) out << a.Url(true) << '\n';
}

std::vector<ShareAddress> ShareBook::All() {
    std::lock_guard lock(mutex_);
    return Read();
}

std::optional<ShareAddress> ShareBook::Find(const ShareAddress &share) {
    std::lock_guard lock(mutex_);
    for (const ShareAddress &a : Read())
        if (a.SameShare(share)) return a;
    return std::nullopt;
}

void ShareBook::Remember(const ShareAddress &a, const std::string &password) {
    if (a.share.empty()) return;
    std::lock_guard lock(mutex_);
    std::vector<ShareAddress> all = Read();
    for (const ShareAddress &old : all) // another user's password, kept for the same share, goes with it
        if (old.SameShare(a) && (Lower(old.user) != Lower(a.user) || Lower(old.domain) != Lower(a.domain))) secrets_.Erase(SecretKey(old));
    all.erase(std::remove_if(all.begin(), all.end(), [&](const ShareAddress &o) { return o.SameShare(a); }), all.end());
    all.insert(all.begin(), a);
    if (all.size() > kMax) {
        for (size_t i = kMax; i < all.size(); ++i) secrets_.Erase(SecretKey(all[i]));
        all.resize(kMax);
    }
    Write(all);
    if (a.user.empty()) secrets_.Erase(SecretKey(a));
    else if (!password.empty()) secrets_.Put(SecretKey(a), password);
}

void ShareBook::Forget(const ShareAddress &a) {
    std::lock_guard lock(mutex_);
    std::vector<ShareAddress> all = Read();
    for (const ShareAddress &old : all)
        if (old.SameShare(a)) secrets_.Erase(SecretKey(old));
    all.erase(std::remove_if(all.begin(), all.end(), [&](const ShareAddress &o) { return o.SameShare(a); }), all.end());
    Write(all);
}

std::optional<std::string> ShareBook::Password(const ShareAddress &a) {
    if (a.user.empty()) return std::nullopt;
    return secrets_.Get(SecretKey(a));
}

} // namespace infinity::core::shares
