# PROGRESS

**Language:** C++17.
**Dependencies:** zlib only. SHA-1 is bundled (`src/sha1.cpp`) so the build has no
crypto dependency; no Git library is used anywhere.
**Stages complete:** 1, 2, 3, 4. Stretch goals (Stage 5+) not started.

```bash
make            # builds ./mygit
make test       # unit tests + full end-to-end stage verification
```

---

## Stage 1 — object model and plumbing ✅

`init`, `hash-object`, `cat-file -p/-t/-s`, `write-tree`, `commit-tree`, refs, `log`.

Objects are `SHA-1("<type> <len>\0<content>")`, zlib-deflated, stored at
`.mygit/objects/xx/yyyy…`. Verified byte-identical to real Git: `mygit hash-object`
and `git hash-object --stdin` agree, and `GIT_DIR=.mygit git cat-file -p <hash>`
reads our commits and trees.

## Stage 2 — porcelain ✅

Index, `add`, `status`, `commit`, `branch`, `checkout` (incl. detached HEAD), `ls-files`.

## Stage 3 — Myers diff ✅

`myersDiff` in `src/diff.cpp` is the greedy forward O(ND) algorithm with the V-array
trace and backtracking. `diff` / `diff --cached` render unified output with `@@` hunk
headers. `naiveLcsDiff` is kept as a benchmark baseline and as a test oracle — a
randomised test asserts both find the *same* minimal edit distance across 300 random
input pairs. Numbers in `BENCHMARKS.md`.

## Stage 4 — three-way merge ✅

`merge <branch>` finds the merge base, three-way merges each file via the Stage 3
engine, auto-merges non-overlapping hunks, writes `<<<<<<< / ======= / >>>>>>>`
markers on real conflicts, records `MERGE_HEAD` + `MERGE_MSG`, and finalises a
two-parent merge commit (immediately if clean, or on the next `commit` after the user
resolves and `add`s). Fast-forward and already-up-to-date cases handled.
`log --graph` is present but minimal (`*` / `*-.` markers, no lane drawing).

---

## Corrections made to the original spec

Places where the spec as written was wrong or underspecified, and what this
implementation does instead:

1. **`git cat-file` cannot read a `.mygit` directory as written.** The Stage 1 exit
   criterion says a real Git install should read our objects, but Git refuses to
   treat a directory as a repository without a `config` file, and won't look in
   `.mygit` by default. `init` therefore writes a minimal
   `[core] repositoryformatversion = 0` config, and the invocation is
   `GIT_DIR=.mygit git cat-file -p <hash>`. Without this the criterion is
   unachievable.
2. **Tree sort order.** The spec says "a sorted list of entries" but omits Git's
   actual rule: a directory entry sorts as though its name ended in `/`. So
   `lib.txt` sorts *before* the directory `lib`. Sorting plainly by name yields trees
   that hash differently from Git's whenever a directory name is a prefix of a
   sibling. Implemented in `TreeEntry::sortKey()` and unit-tested.
3. **Tree entry encoding.** The spec says entries carry "the SHA-1" without noting
   that inside a tree object the hash is **20 raw bytes, not 40 hex chars**, and that
   the directory mode is `40000` — five digits, unlike the 6-digit file modes. Both
   are required for hash compatibility. (`cat-file -p` zero-pads to 6 for display
   only, matching `git ls-tree`.)
4. **Myers does not produce a smaller edit script than LCS.** Stage 3 asks to compare
   "edit script size and running time", but both algorithms are minimal by
   construction, so the sizes are always equal. The meaningful comparison — and the
   one `BENCHMARKS.md` makes — is time and *space*: O((N+M)D) / O(N+M) vs
   O(NM) / O(NM). The size equality is repurposed as a correctness oracle in tests.
5. **"The" merge base doesn't always exist.** Stage 4 says "lowest common ancestor",
   singular. A DAG with criss-cross merges can have several minimal common ancestors.
   We compute the common set, discard candidates that are ancestors of another
   candidate, and take the lexicographically smallest of the rest. Real Git
   recursively merges the candidates into a virtual base (`-s recursive`); that is a
   real limitation here.
6. **Conflicted files must not be staged.** The spec doesn't say what the index holds
   mid-merge. We deliberately *remove* conflicted paths from the index so `commit`
   cannot record a file containing conflict markers until the user resolves it and
   runs `add`.

## Deviations from real Git (intentional)

- **Index format**: plain text `<mode> <sha1> <path>` per line, not Git's binary
  `DIRC`. Permitted by the spec; keeps the staging area inspectable. Consequence:
  real `git status` can't be run against `.mygit` (object/tree/commit inspection
  still works).
- No stat cache in the index, so `status` re-hashes file contents instead of
  comparing mtime/size first. Correct, just slower on large trees.
- Default branch is `main`; `.mygit/` instead of `.git/` as specified.

## C++-specific notes

- `src/sha1.cpp` is a stock implementation of FIPS 180-1, included purely to avoid an
  OpenSSL dependency. It is explicitly *not* part of the project's original work —
  the spec permits using a standard hash library, and swapping in OpenSSL's `SHA1()`
  is a two-line change inside `sha1Raw`. Don't claim it as a contribution in
  interviews; it's covered by a known-answer test and nothing more.
- `std::filesystem` handles path and directory work, so the build needs a reasonably
  modern toolchain (GCC 9+/Clang 9+; older libstdc++ may need `-lstdc++fs`).
- Errors are thrown as `std::runtime_error` and caught once in `main`, which keeps
  every command body free of error plumbing.
- The test binary compiles the same sources with `-DMYGIT_NO_MAIN` to suppress the
  CLI's `main()`.

## Known limitations

- Text merges only — binary files are treated as lines and will merge nonsensically.
- Single merge base (see correction 5); no recursive merge strategy.
- No packfiles, remotes, tags, rebase, reflog, or `.mygitignore`.
- Myers is the O(ND) greedy variant, not the linear-space divide-and-conquer
  refinement; worst case (wholly dissimilar files) is O(N²) time.
- `checkout` overwrites working-tree files without checking for uncommitted local
  changes — real Git would refuse. Don't lose work with it.
- Whole files are read into memory for hashing and diffing; no streaming.

## Suggested next stage (Stage 5)

Packfiles are the highest-value stretch goal: they force delta compression and a
second binary format, and give a concrete "loose objects vs pack" space-savings
number that demos well. Rename detection is the cheapest add, since the similarity
scoring reuses the diff engine already built.
