// index.cpp — the staging area.
//
// DEVIATION from real Git: instead of the binary DIRC format, the index is a
// sorted plain-text file, one entry per line:
//
//     <mode> <sha1-hex> <path>\n
//
// Paths are repo-relative and always use '/'. The spec permits a documented
// custom index format; the object/tree/commit formats — the parts real Git
// tooling must read — remain byte-compatible.

#include "mygit.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace mygit {
namespace {
std::string indexPath() { return (fs::path(repoDir()) / "index").string(); }
}  // namespace

EntryMap readIndex() {
    EntryMap idx;
    auto data = readFileIfExists(indexPath());
    if (!data) return idx;

    std::istringstream ss(*data);
    std::string line;
    while (std::getline(ss, line)) {
        if (line.empty()) continue;
        size_t s1 = line.find(' ');
        size_t s2 = line.find(' ', s1 + 1);
        if (s1 == std::string::npos || s2 == std::string::npos)
            throw std::runtime_error("malformed index line: " + line);
        std::string path = line.substr(s2 + 1);
        idx[path] = TreeEntry{line.substr(0, s1), path, line.substr(s1 + 1, s2 - s1 - 1)};
    }
    return idx;
}

void writeIndex(const EntryMap& idx) {
    std::ostringstream out;
    for (const auto& [path, e] : idx) {  // std::map keeps this sorted
        out << e.mode << " " << e.hash << " " << path << "\n";
    }
    writeFileAtomic(indexPath(), out.str());
}

std::vector<std::string> listWorkFiles() {
    std::vector<std::string> out;
    fs::path wt(workTree());

    for (auto it = fs::recursive_directory_iterator(
             wt, fs::directory_options::skip_permission_denied);
         it != fs::recursive_directory_iterator(); ++it) {
        const fs::path& p = it->path();
        std::string name = p.filename().string();
        if (it->is_directory()) {
            if (name == kRepoDirName || name == ".git") it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file() && !it->is_symlink()) continue;
        out.push_back(fs::relative(p, wt).generic_string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string fileMode(const std::string& path) {
    auto st = fs::symlink_status(path);
    if (fs::is_symlink(st)) return kModeLink;
    auto perms = st.permissions();
    bool exec = (perms & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) !=
                fs::perms::none;
    return exec ? kModeExec : kModeFile;
}

EntryMap headTree() {
    EntryMap out;
    std::string h = resolveHEAD();
    if (h.empty()) return out;
    flattenTree(parseCommit(h).tree, "", out);
    return out;
}

}  // namespace mygit
