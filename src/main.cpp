// main.cpp — the command line interface.

#include "mygit.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace mygit {
namespace {

// ---------- small helpers ----------

std::string hashOf(const EntryMap& m, const std::string& p) {
    auto it = m.find(p);
    return it == m.end() ? "" : it->second.hash;
}

std::vector<std::string> unionPaths(std::initializer_list<const EntryMap*> maps) {
    std::set<std::string> set;
    for (const auto* m : maps)
        for (const auto& [p, _] : *m) set.insert(p);
    return {set.begin(), set.end()};
}

std::string mergeHead() {
    auto s = readFileIfExists((fs::path(repoDir()) / "MERGE_HEAD").string());
    if (!s) return "";
    std::string out = *s;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

void clearMergeState() {
    fs::remove(fs::path(repoDir()) / "MERGE_HEAD");
    fs::remove(fs::path(repoDir()) / "MERGE_MSG");
}

void printGroup(const std::string& title, std::vector<std::string> items) {
    if (items.empty()) return;
    std::sort(items.begin(), items.end());
    std::cout << "\n" << title << "\n";
    for (const auto& i : items) std::cout << "        " << i << "\n";
}

std::string flagValue(const std::vector<std::string>& args, const std::string& flag) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == flag) return args[i + 1];
    return "";
}

// ---------- Stage 1 ----------

void cmdInit(const std::vector<std::string>& args) {
    fs::path dir = args.empty() ? fs::path(".") : fs::path(args[0]);
    fs::path gd = dir / kRepoDirName;
    fs::create_directories(gd / "objects");
    fs::create_directories(gd / "refs" / "heads");
    fs::create_directories(gd / "refs" / "tags");
    writeFileAtomic((gd / "HEAD").string(), "ref: refs/heads/main\n");
    // A minimal config makes `GIT_DIR=.mygit git cat-file -p <hash>` work: real
    // Git refuses to treat a directory as a repository without one.
    writeFileAtomic((gd / "config").string(),
                    "[core]\n\trepositoryformatversion = 0\n\tfilemode = true\n\tbare = false\n");
    std::cout << "Initialized empty mygit repository in " << fs::absolute(gd).string() << "\n";
}

void cmdHashObject(const std::vector<std::string>& args) {
    bool write = false;
    std::string path;
    for (const auto& a : args) {
        if (a == "-w") write = true;
        else path = a;
    }
    if (path.empty()) throw std::runtime_error("usage: hash-object [-w] <file>");
    std::string data = readFileOrThrow(path);
    std::cout << (write ? writeObject("blob", data) : objectId("blob", data)) << "\n";
}

void cmdCatFile(const std::vector<std::string>& args) {
    if (args.size() < 2) throw std::runtime_error("usage: cat-file (-p|-t|-s) <object>");
    Object obj = readObject(args[1]);
    const std::string& flag = args[0];

    if (flag == "-t") {
        std::cout << obj.type << "\n";
    } else if (flag == "-s") {
        std::cout << obj.content.size() << "\n";
    } else if (flag == "-p") {
        if (obj.type == "tree") {
            for (const auto& e : parseTree(obj.content)) {
                std::string mode = e.mode;
                while (mode.size() < 6) mode.insert(mode.begin(), '0');  // display as git does
                std::cout << mode << " " << e.typeName() << " " << e.hash << "\t" << e.name << "\n";
            }
        } else {
            std::cout.write(obj.content.data(), std::streamsize(obj.content.size()));
        }
    } else {
        throw std::runtime_error("unknown flag " + flag);
    }
}

void cmdWriteTree(const std::vector<std::string>&) {
    EntryMap files;
    fs::path wt(workTree());
    for (const auto& p : listWorkFiles()) {
        std::string abs = (wt / fs::path(p)).string();
        files[p] = TreeEntry{fileMode(abs), p, writeObject("blob", readFileOrThrow(abs))};
    }
    std::cout << buildTreeFromPaths(files) << "\n";
}

void cmdCommitTree(const std::vector<std::string>& args) {
    std::string tree, message;
    std::vector<std::string> parents;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "-p" && i + 1 < args.size()) parents.push_back(resolveRevision(args[++i]));
        else if (args[i] == "-m" && i + 1 < args.size()) message = args[++i];
        else tree = args[i];
    }
    if (tree.empty() || message.empty())
        throw std::runtime_error("usage: commit-tree <tree> [-p <parent>] -m <message>");
    std::cout << writeCommit(resolveObject(tree), parents, message) << "\n";
}

void cmdLog(const std::vector<std::string>& args) {
    bool graph = std::find(args.begin(), args.end(), "--graph") != args.end();
    std::string head = resolveHEAD();
    if (head.empty()) throw std::runtime_error("no commits yet");

    // Collect the reachable DAG, then order newest-first by author timestamp.
    std::set<std::string> seen;
    std::vector<std::string> stack{head};
    std::vector<Commit> commits;
    while (!stack.empty()) {
        std::string h = stack.back();
        stack.pop_back();
        if (h.empty() || seen.count(h)) continue;
        seen.insert(h);
        Commit c = parseCommit(h);
        for (const auto& p : c.parents) stack.push_back(p);
        commits.push_back(std::move(c));
    }
    std::stable_sort(commits.begin(), commits.end(), [](const Commit& a, const Commit& b) {
        return identTimestamp(a.author) > identTimestamp(b.author);
    });

    for (const auto& c : commits) {
        std::string prefix;
        if (graph) prefix = c.parents.size() > 1 ? "*-. " : "* ";
        std::string who, when;
        formatIdent(c.author, who, when);
        std::cout << prefix << "commit " << c.hash << "\n";
        if (c.parents.size() > 1)
            std::cout << "Merge: " << shortHash(c.parents[0]) << " " << shortHash(c.parents[1])
                      << "\n";
        std::cout << "Author: " << who << "\nDate:   " << when << "\n\n";
        std::istringstream ms(c.message);
        std::string line;
        while (std::getline(ms, line)) std::cout << "    " << line << "\n";
        std::cout << "\n";
    }
}

// ---------- Stage 2 ----------

void cmdAdd(const std::vector<std::string>& args) {
    if (args.empty()) throw std::runtime_error("usage: add <path>... | add .");
    fs::path wt(workTree());
    EntryMap idx = readIndex();
    std::vector<std::string> all = listWorkFiles();

    std::vector<std::string> targets;
    for (const auto& a : args) {
        if (a == "." || a == "-A") {
            targets = all;
            break;
        }
        std::string rel = fs::relative(fs::absolute(a), wt).generic_string();
        if (fs::is_directory(a)) {
            for (const auto& p : all)
                if (p.rfind(rel + "/", 0) == 0) targets.push_back(p);
            continue;
        }
        targets.push_back(rel);
    }

    for (const auto& p : targets) {
        std::string abs = (wt / fs::path(p)).string();
        auto data = readFileIfExists(abs);
        if (!data) {
            idx.erase(p);  // `add` on a deleted path stages the deletion
            continue;
        }
        idx[p] = TreeEntry{fileMode(abs), p, writeObject("blob", *data)};
    }
    writeIndex(idx);
}

void cmdLsFiles(const std::vector<std::string>&) {
    for (const auto& [p, e] : readIndex()) std::cout << e.mode << " " << e.hash << " " << p << "\n";
}

void cmdStatus(const std::vector<std::string>&) {
    std::string branch = currentBranch();
    if (branch.empty()) std::cout << "HEAD detached at " << shortHash(resolveHEAD()) << "\n";
    else std::cout << "On branch " << branch.substr(std::string("refs/heads/").size()) << "\n";

    std::string mh = mergeHead();
    if (!mh.empty()) std::cout << "You have unmerged paths (merging " << shortHash(mh) << ")\n";

    EntryMap idx = readIndex(), head = headTree();
    std::vector<std::string> work = listWorkFiles();
    std::set<std::string> workSet(work.begin(), work.end());
    fs::path wt(workTree());

    std::vector<std::string> staged, modified, deleted, untracked;
    for (const auto& [p, e] : idx)
        if (hashOf(head, p) != e.hash) staged.push_back(p);
    for (const auto& [p, e] : head)
        if (!idx.count(p)) staged.push_back(p + " (deleted)");
    for (const auto& p : work) {
        auto it = idx.find(p);
        if (it == idx.end()) {
            untracked.push_back(p);
            continue;
        }
        if (objectId("blob", readFileOrThrow((wt / fs::path(p)).string())) != it->second.hash)
            modified.push_back(p);
    }
    for (const auto& [p, e] : idx)
        if (!workSet.count(p)) deleted.push_back(p);

    printGroup("Changes to be committed:", staged);
    printGroup("Changes not staged for commit:", modified);
    printGroup("Deleted in working tree:", deleted);
    printGroup("Untracked files:", untracked);
    if (staged.empty() && modified.empty() && deleted.empty() && untracked.empty())
        std::cout << "nothing to commit, working tree clean\n";
}

void cmdCommit(const std::vector<std::string>& args) {
    std::string message = flagValue(args, "-m");
    if (message.empty()) throw std::runtime_error("usage: commit -m <message>");

    EntryMap idx = readIndex();
    if (idx.empty()) throw std::runtime_error("nothing to commit - index is empty");
    std::string tree = buildTreeFromPaths(idx);

    std::vector<std::string> parents;
    std::string head = resolveHEAD();
    if (!head.empty()) parents.push_back(head);
    std::string mh = mergeHead();
    if (!mh.empty()) parents.push_back(mh);

    // Refuse an empty commit — unless finishing a merge, whose tree may be identical.
    if (!head.empty() && mh.empty() && parseCommit(head).tree == tree)
        throw std::runtime_error("nothing to commit, working tree clean");

    std::string h = writeCommit(tree, parents, message);
    std::string branch = currentBranch();
    if (branch.empty()) setHEAD(h);  // stay detached
    else updateRef(branch, h);
    if (!mh.empty()) clearMergeState();

    std::string label = branch.empty() ? "detached" : branch.substr(11);
    std::cout << "[" << label << " " << shortHash(h) << "] " << message << "\n";
}

void cmdBranch(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::string cur = currentBranch();
        for (const auto& b : listBranches())
            std::cout << (("refs/heads/" + b) == cur ? "* " : "  ") << b << "\n";
        return;
    }
    std::string head = resolveHEAD();
    if (head.empty()) throw std::runtime_error("cannot create a branch before the first commit");
    updateRef("refs/heads/" + args[0], head);
}

void cmdCheckout(const std::vector<std::string>& args) {
    if (args.empty()) throw std::runtime_error("usage: checkout <branch|commit>");
    const std::string& target = args[0];
    std::string commitHash = resolveRevision(target);

    EntryMap newTree;
    flattenTree(parseCommit(commitHash).tree, "", newTree);

    EntryMap idx = readIndex();
    fs::path wt(workTree());

    // Drop tracked files absent from the target tree, then materialise the tree.
    for (const auto& [p, e] : idx)
        if (!newTree.count(p)) fs::remove(wt / fs::path(p));
    for (const auto& [p, e] : newTree)
        writeFileAtomic((wt / fs::path(p)).string(), blobText(e.hash), e.mode == kModeExec);
    writeIndex(newTree);

    if (!readRef("refs/heads/" + target).empty()) {
        setHEAD("ref: refs/heads/" + target);
        std::cout << "Switched to branch '" << target << "'\n";
    } else {
        setHEAD(commitHash);
        std::cout << "Note: switching to '" << shortHash(commitHash)
                  << "'. You are in detached HEAD state.\n";
    }
}

// ---------- Stage 3 ----------

void cmdDiff(const std::vector<std::string>& args) {
    bool cached = false;
    std::string only;
    for (const auto& a : args) {
        if (a == "--cached" || a == "--staged") cached = true;
        else only = a;
    }
    EntryMap idx = readIndex();
    fs::path wt(workTree());

    if (cached) {
        EntryMap head = headTree();
        for (const auto& p : unionPaths({&head, &idx})) {
            if (!only.empty() && p != only) continue;
            std::cout << diffText(p, p, blobText(hashOf(head, p)), blobText(hashOf(idx, p)));
        }
        return;
    }

    std::set<std::string> paths;
    for (const auto& p : listWorkFiles()) paths.insert(p);
    for (const auto& [p, e] : idx) paths.insert(p);

    for (const auto& p : paths) {
        if (!only.empty() && p != only) continue;
        std::string a = blobText(hashOf(idx, p));
        auto b = readFileIfExists((wt / fs::path(p)).string());
        if (!idx.count(p) && a.empty()) continue;  // untracked: git diff stays quiet too
        std::cout << diffText(p, p, a, b.value_or(""));
    }
}

void cmdBench(const std::vector<std::string>& args) {
    bool myersOnly = false;
    std::vector<std::string> files;
    for (const auto& a : args) {
        if (a == "--myers-only") myersOnly = true;
        else files.push_back(a);
    }
    if (files.size() != 2) throw std::runtime_error("usage: bench [--myers-only] <fileA> <fileB>");

    Lines a = splitLines(readFileOrThrow(files[0]));
    Lines b = splitLines(readFileOrThrow(files[1]));
    using clock = std::chrono::steady_clock;

    auto t0 = clock::now();
    auto mo = myersDiff(a, b);
    double tMyers = std::chrono::duration<double, std::milli>(clock::now() - t0).count();

    std::cout << "lines: A=" << a.size() << " B=" << b.size() << "\n";
    std::cout << "myers : " << editCount(mo) << " edits  " << tMyers << " ms\n";
    if (myersOnly) return;

    auto t1 = clock::now();
    auto lo = naiveLcsDiff(a, b);
    double tLcs = std::chrono::duration<double, std::milli>(clock::now() - t1).count();
    std::cout << "lcs   : " << editCount(lo) << " edits  " << tLcs << " ms  (DP table cells: "
              << a.size() * b.size() << ")\n";
}

// ---------- Stage 4 ----------

void applyMergeResult(const fs::path& wt, EntryMap& idx, const std::string& p,
                      const std::string& hash, const EntryMap& ourTree, const EntryMap& theirTree) {
    if (hash.empty()) {
        fs::remove(wt / fs::path(p));
        idx.erase(p);
        return;
    }
    std::string mode = kModeFile;
    if (auto it = ourTree.find(p); it != ourTree.end()) mode = it->second.mode;
    else if (auto it2 = theirTree.find(p); it2 != theirTree.end()) mode = it2->second.mode;

    writeFileAtomic((wt / fs::path(p)).string(), blobText(hash), mode == kModeExec);
    idx[p] = TreeEntry{mode, p, hash};
}

void cmdMerge(const std::vector<std::string>& args) {
    if (args.empty()) throw std::runtime_error("usage: merge <branch>");
    const std::string& target = args[0];
    if (!mergeHead().empty())
        throw std::runtime_error(
            "a merge is already in progress; resolve conflicts and run `commit -m ...`");

    std::string ours = resolveHEAD();
    if (ours.empty()) throw std::runtime_error("no commits yet");
    std::string theirs = resolveRevision(target);

    if (isAncestor(theirs, ours)) {
        std::cout << "Already up to date.\n";
        return;
    }
    if (isAncestor(ours, theirs)) {
        std::cout << "Fast-forward to " << shortHash(theirs) << "\n";
        cmdCheckout({target});
        return;
    }

    std::string base = mergeBase(ours, theirs);
    EntryMap baseTree, ourTree, theirTree;
    if (!base.empty()) flattenTree(parseCommit(base).tree, "", baseTree);
    flattenTree(parseCommit(ours).tree, "", ourTree);
    flattenTree(parseCommit(theirs).tree, "", theirTree);

    std::string branch = currentBranch();
    std::string ourLabel = branch.empty() ? "HEAD" : branch.substr(11);

    fs::path wt(workTree());
    EntryMap idx = readIndex();
    std::vector<std::string> conflicts;

    for (const auto& p : unionPaths({&baseTree, &ourTree, &theirTree})) {
        std::string bh = hashOf(baseTree, p), oh = hashOf(ourTree, p), th = hashOf(theirTree, p);

        if (oh == th) {  // both sides agree (including both deleting)
            applyMergeResult(wt, idx, p, oh, ourTree, theirTree);
            continue;
        }
        if (oh == bh) {  // only they changed it
            applyMergeResult(wt, idx, p, th, ourTree, theirTree);
            continue;
        }
        if (th == bh) {  // only we changed it
            applyMergeResult(wt, idx, p, oh, ourTree, theirTree);
            continue;
        }

        if (oh.empty() || th.empty()) {
            // modify/delete: Git calls this a conflict rather than silently
            // picking a side. Keep the surviving content and flag it.
            applyMergeResult(wt, idx, p, oh.empty() ? th : oh, ourTree, theirTree);
            conflicts.push_back(p + " (modify/delete)");
            continue;
        }

        bool conflicted = false;
        std::string merged =
            mergeText(blobText(bh), blobText(oh), blobText(th), ourLabel, target, conflicted);
        writeFileAtomic((wt / fs::path(p)).string(), merged);

        if (conflicted) {
            conflicts.push_back(p);
            // Deliberately NOT staged: a conflicted file must not be committable
            // until the user resolves it and runs `add`.
            idx.erase(p);
        } else {
            idx[p] = TreeEntry{ourTree.at(p).mode, p, writeObject("blob", merged)};
            std::cout << "Auto-merging " << p << "\n";
        }
    }
    writeIndex(idx);

    if (!conflicts.empty()) {
        writeFileAtomic((fs::path(repoDir()) / "MERGE_HEAD").string(), theirs + "\n");
        writeFileAtomic((fs::path(repoDir()) / "MERGE_MSG").string(),
                        "Merge branch '" + target + "'\n");
        std::sort(conflicts.begin(), conflicts.end());
        for (const auto& c : conflicts)
            std::cout << "CONFLICT (content): Merge conflict in " << c << "\n";
        std::cout << "Automatic merge failed; fix conflicts, `add` them, then run `commit -m ...`.\n";
        return;
    }

    std::string h = writeCommit(buildTreeFromPaths(idx), {ours, theirs},
                                "Merge branch '" + target + "'");
    if (branch.empty()) setHEAD(h);
    else updateRef(branch, h);
    std::cout << "Merge made by the 3-way strategy. [" << shortHash(h) << "]\n";
}

void usage() {
    std::cout <<
        R"(mygit - a Git implementation from scratch

plumbing:
  init                                  create a .mygit repository
  hash-object [-w] <file>               compute (and optionally store) a blob id
  cat-file (-p|-t|-s) <object>          print an object's contents or type
  write-tree                            build a tree from the working directory
  commit-tree <tree> [-p <parent>] -m <msg>
  ls-files                              print the staging area

porcelain:
  add <path>... | add .                 stage files
  status                                show staged / unstaged / untracked
  commit -m <msg>                       commit the index
  branch [<name>]                       list or create branches
  checkout <branch|commit>              move HEAD and the working tree
  log [--graph]                         walk the commit DAG
  diff [--cached] [<path>]              unified diff (Myers)
  merge <branch>                        three-way merge with conflict markers

benchmarks:
  bench [--myers-only] <fileA> <fileB>  Myers vs naive LCS
)";
}

}  // namespace

int runCommand(const std::string& cmd, const std::vector<std::string>& args) {
    if (cmd == "init") cmdInit(args);
    else if (cmd == "hash-object") cmdHashObject(args);
    else if (cmd == "cat-file") cmdCatFile(args);
    else if (cmd == "write-tree") cmdWriteTree(args);
    else if (cmd == "commit-tree") cmdCommitTree(args);
    else if (cmd == "log") cmdLog(args);
    else if (cmd == "add") cmdAdd(args);
    else if (cmd == "status") cmdStatus(args);
    else if (cmd == "commit") cmdCommit(args);
    else if (cmd == "branch") cmdBranch(args);
    else if (cmd == "checkout") cmdCheckout(args);
    else if (cmd == "diff") cmdDiff(args);
    else if (cmd == "merge") cmdMerge(args);
    else if (cmd == "ls-files") cmdLsFiles(args);
    else if (cmd == "bench") cmdBench(args);
    else if (cmd == "help" || cmd == "-h" || cmd == "--help") usage();
    else throw std::runtime_error("unknown command '" + cmd + "'");
    return 0;
}

}  // namespace mygit

#ifndef MYGIT_NO_MAIN
int main(int argc, char** argv) {
    if (argc < 2) {
        mygit::runCommand("help", {});
        return 1;
    }
    std::vector<std::string> args(argv + 2, argv + argc);
    try {
        return mygit::runCommand(argv[1], args);
    } catch (const std::exception& e) {
        std::cerr << "mygit: " << e.what() << "\n";
        return 1;
    }
}
#endif
