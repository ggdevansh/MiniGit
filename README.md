# mygit — Git from scratch, in C++

A working version control tool implementing Git's object model, staging area, the
Myers diff algorithm, and three-way merge with conflict detection. No Git library is
used; zlib is the only dependency (SHA-1 is bundled).

Objects written by this tool are **byte-identical to real Git's**, so real `git` can
inspect a repository this tool created:

```bash
make

mkdir demo && cd demo
../mygit init
echo hello > a.txt
../mygit add .
../mygit commit -m "first commit"

# real git reading our objects:
GIT_DIR=.mygit git cat-file -p $(cat .mygit/refs/heads/main)
```

## Verify it works

```bash
make test    # unit tests (Myers vs LCS equivalence, merge semantics, tree ordering,
             # known-answer hashes) plus ./test.sh, which checks every stage's exit
             # criteria including real-git interop
```

## Commands

```
plumbing:  init · hash-object [-w] · cat-file (-p|-t|-s) · write-tree · commit-tree · ls-files
porcelain: add · status · commit -m · branch · checkout · log [--graph] · diff [--cached] · merge
bench:     bench [--myers-only] <fileA> <fileB>
```

## Layout

| file | what's in it |
|---|---|
| `include/mygit.hpp` | all declarations and the core structs |
| `src/sha1.cpp`      | SHA-1 + hex helpers (stock algorithm, avoids an OpenSSL dep) |
| `src/object.cpp`    | content-addressable store: framing, zlib, loose-object layout |
| `src/tree.cpp`      | tree serialization/parsing, Git's sort rule, tree building |
| `src/commit.cpp`    | commit objects, refs, HEAD, revision resolution |
| `src/index.cpp`     | staging area, working-tree walk |
| `src/diff.cpp`      | **Myers O(ND)**, naive LCS baseline, unified-diff renderer |
| `src/merge.cpp`     | merge base, three-way merge, conflict markers |
| `src/main.cpp`      | CLI |
| `tests/tests.cpp`   | unit tests, no framework |

## The three things worth explaining in an interview

**1. Content-addressable storage.** Every object is named by
`SHA-1("<type> <length>\0<content>")`. That one decision gives you dedup for free
(identical file contents anywhere in history are one blob on disk), immutability
(changing content changes the name), and integrity checking. A commit names a tree, a
tree names blobs and subtrees, so a commit hash transitively fingerprints an entire
snapshot — which is also why history is a DAG of hashes rather than a chain of
patches.

**2. Myers diff.** Model the diff as a path through an edit graph: horizontal =
delete, vertical = insert, diagonal = free match. For each edit count `D`, track the
furthest `x` reachable on each diagonal `k = x - y` in a single array `V`, extend by
one edit, then "snake" down the diagonal while lines match. The first `D` reaching
the far corner is the minimal edit distance. O((N+M)·D) time, O(N+M) space — versus
O(N·M) both ways for the LCS DP. See `BENCHMARKS.md`: same edit script, ~85× faster
at 10k lines, and the DP gets OOM-killed at 50k where Myers finishes.

**3. Three-way merge.** Merging needs a *base* because a two-way diff can't tell "you
added this line" from "they deleted it". So we find the merge base (lowest common
ancestor in the commit DAG), diff base→ours and base→theirs, and express both as
replacements anchored to *base* line numbers. Non-overlapping base ranges are
independent changes and both apply; overlapping ranges with different content are a
real conflict and get markers. Identical edits on both sides collapse to one. That's
the whole trick — the diff engine does the work, the base makes the answer
well-defined.

Design decisions, spec corrections, and known limitations are in `PROGRESS.md`.
