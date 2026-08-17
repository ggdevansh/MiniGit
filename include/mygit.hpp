// mygit.hpp — shared declarations for the mygit C++ implementation.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace mygit {

inline const char* kRepoDirName = ".mygit";

// Git file modes. Note: a tree is "40000" — five digits, no leading zero.
inline const char* kModeFile = "100644";
inline const char* kModeExec = "100755";
inline const char* kModeLink = "120000";
inline const char* kModeTree = "40000";

// ---------- sha1.cpp ----------
// Returns the 40-char lowercase hex digest of `data`.
std::string sha1Hex(const std::string& data);
// Returns the raw 20-byte digest.
std::string sha1Raw(const std::string& data);

std::string toHex(const std::string& raw);
std::string fromHex(const std::string& hex);

// ---------- object.cpp ----------
std::string repoDir();   // absolute path of the .mygit directory
std::string workTree();  // absolute path of its parent

// Git's object id: SHA-1("<type> <length>\0<content>").
std::string objectId(const std::string& type, const std::string& content);

// Stores a zlib-deflated object; idempotent. Returns its id.
std::string writeObject(const std::string& type, const std::string& content);

std::string resolveObject(const std::string& prefix);  // expand abbreviated hash

struct Object {
    std::string type;
    std::string content;
};
Object readObject(const std::string& id);

std::string zlibCompress(const std::string& in);
std::string zlibDecompress(const std::string& in);

std::string readFileOrThrow(const std::string& path);
std::optional<std::string> readFileIfExists(const std::string& path);
void writeFileAtomic(const std::string& path, const std::string& data, bool exec = false);

// ---------- tree.cpp ----------
struct TreeEntry {
    std::string mode;
    std::string name;  // basename in a tree object; full repo path in flat maps
    std::string hash;  // hex

    bool isTree() const { return mode == kModeTree; }
    std::string typeName() const { return isTree() ? "tree" : "blob"; }
    // Git sorts a directory as though its name ended in '/'.
    std::string sortKey() const { return isTree() ? name + "/" : name; }
};

using EntryMap = std::map<std::string, TreeEntry>;  // repo-relative path -> entry

std::string serializeTree(std::vector<TreeEntry> entries);
std::vector<TreeEntry> parseTree(const std::string& content);
std::string writeTreeObject(std::vector<TreeEntry> entries);

void flattenTree(const std::string& hash, const std::string& prefix, EntryMap& out);
std::string buildTreeFromPaths(const EntryMap& files);

// ---------- commit.cpp ----------
struct Commit {
    std::string hash;
    std::string tree;
    std::vector<std::string> parents;
    std::string author;
    std::string committer;
    std::string message;
};

std::string identity();
std::string writeCommit(const std::string& tree,
                        const std::vector<std::string>& parents,
                        const std::string& message);
Commit parseCommit(const std::string& hash);
void formatIdent(const std::string& ident, std::string& who, std::string& when);
int64_t identTimestamp(const std::string& ident);

std::string readHEAD();
std::string currentBranch();  // "refs/heads/x", or "" when detached
std::string resolveHEAD();    // commit hash, or "" on an unborn branch
std::string readRef(const std::string& ref);
void updateRef(const std::string& ref, const std::string& hash);
void setHEAD(const std::string& content);
std::string resolveRevision(const std::string& rev);
std::vector<std::string> listBranches();
std::string shortHash(const std::string& h);

// ---------- index.cpp ----------
EntryMap readIndex();
void writeIndex(const EntryMap& idx);
std::vector<std::string> listWorkFiles();
std::string fileMode(const std::string& path);
EntryMap headTree();

// ---------- diff.cpp ----------
enum class OpKind { Eq, Del, Ins };

struct Op {
    OpKind kind;
    std::string text;
    int aIdx;  // index in a for Eq/Del, -1 otherwise
    int bIdx;  // index in b for Eq/Ins, -1 otherwise
};

using Lines = std::vector<std::string>;

Lines splitLines(const std::string& s);
std::vector<Op> myersDiff(const Lines& a, const Lines& b);
std::vector<Op> naiveLcsDiff(const Lines& a, const Lines& b);
int editCount(const std::vector<Op>& ops);
std::string unifiedDiff(const std::string& pathA, const std::string& pathB,
                        const std::vector<Op>& ops, int context);
std::string diffText(const std::string& pathA, const std::string& pathB,
                     const std::string& a, const std::string& b);

// ---------- merge.cpp ----------
std::set<std::string> ancestors(const std::string& hash);
bool isAncestor(const std::string& maybeAncestor, const std::string& of);
std::string mergeBase(const std::string& a, const std::string& b);

struct Edit {  // base[start,end) was replaced by lines
    int start;
    int end;
    Lines lines;
};

std::vector<Edit> editsFromDiff(const std::vector<Op>& ops);
// Returns the merged text; sets conflicted when markers were written.
std::string mergeText(const std::string& base, const std::string& ours,
                      const std::string& theirs, const std::string& ourLabel,
                      const std::string& theirLabel, bool& conflicted);
std::string blobText(const std::string& hash);

// ---------- commands (main.cpp) ----------
int runCommand(const std::string& cmd, const std::vector<std::string>& args);

}  // namespace mygit
