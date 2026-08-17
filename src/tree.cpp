// tree.cpp — tree objects: the directory-snapshot half of the object model.

#include "mygit.hpp"

#include <algorithm>
#include <stdexcept>

namespace mygit {

std::string serializeTree(std::vector<TreeEntry> entries) {
    // Git's ordering rule: sort by name, but a directory compares as "name/".
    // '/' (0x2F) > '.' (0x2E), so "lib.txt" sorts before the directory "lib".
    // Sorting plainly by name yields trees that hash differently from real Git's.
    std::sort(entries.begin(), entries.end(),
              [](const TreeEntry& a, const TreeEntry& b) { return a.sortKey() < b.sortKey(); });

    std::string out;
    for (const auto& e : entries) {
        std::string raw = fromHex(e.hash);
        if (raw.size() != 20) throw std::runtime_error("bad hash for " + e.name);
        out += e.mode;
        out += ' ';
        out += e.name;
        out.push_back('\0');
        out += raw;  // the hash is 20 RAW bytes here, not 40 hex chars
    }
    return out;
}

std::vector<TreeEntry> parseTree(const std::string& content) {
    std::vector<TreeEntry> entries;
    size_t i = 0;
    while (i < content.size()) {
        size_t sp = content.find(' ', i);
        if (sp == std::string::npos) throw std::runtime_error("malformed tree: no mode separator");
        std::string mode = content.substr(i, sp - i);
        i = sp + 1;

        size_t nul = content.find('\0', i);
        if (nul == std::string::npos) throw std::runtime_error("malformed tree: no name terminator");
        std::string name = content.substr(i, nul - i);
        i = nul + 1;

        if (i + 20 > content.size()) throw std::runtime_error("malformed tree: truncated hash");
        entries.push_back(TreeEntry{mode, name, toHex(content.substr(i, 20))});
        i += 20;
    }
    return entries;
}

std::string writeTreeObject(std::vector<TreeEntry> entries) {
    return writeObject("tree", serializeTree(std::move(entries)));
}

void flattenTree(const std::string& hash, const std::string& prefix, EntryMap& out) {
    Object obj = readObject(hash);
    if (obj.type == "commit") {
        Commit c = parseCommit(hash);
        flattenTree(c.tree, prefix, out);
        return;
    }
    if (obj.type != "tree") throw std::runtime_error(hash + " is a " + obj.type + ", not a tree");

    for (const auto& e : parseTree(obj.content)) {
        std::string p = prefix.empty() ? e.name : prefix + "/" + e.name;
        if (e.isTree()) {
            flattenTree(e.hash, p, out);
        } else {
            out[p] = TreeEntry{e.mode, p, e.hash};
        }
    }
}

namespace {

// buildSubtree writes the tree object for `prefix` given the flat path->entry map.
std::string buildSubtree(const std::string& prefix, const EntryMap& files) {
    EntryMap direct;                       // basename -> entry
    std::map<std::string, EntryMap> subs;  // dirname -> subset of files

    for (const auto& [path, e] : files) {
        std::string rel = path;
        if (!prefix.empty()) {
            if (path.rfind(prefix + "/", 0) != 0) continue;
            rel = path.substr(prefix.size() + 1);
        }
        size_t slash = rel.find('/');
        if (slash == std::string::npos) {
            direct[rel] = e;
        } else {
            subs[rel.substr(0, slash)][path] = e;
        }
    }

    std::vector<TreeEntry> entries;
    for (const auto& [name, e] : direct) entries.push_back(TreeEntry{e.mode, name, e.hash});
    for (const auto& [dir, sub] : subs) {
        std::string childPrefix = prefix.empty() ? dir : prefix + "/" + dir;
        entries.push_back(TreeEntry{kModeTree, dir, buildSubtree(childPrefix, sub)});
    }
    return writeTreeObject(std::move(entries));
}

}  // namespace

std::string buildTreeFromPaths(const EntryMap& files) { return buildSubtree("", files); }

}  // namespace mygit
