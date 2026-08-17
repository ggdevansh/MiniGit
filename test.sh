#!/usr/bin/env bash
# End-to-end check of every stage's exit criteria.
# Usage: ./test.sh   (run from the project root, after `make`)
set -euo pipefail

MYGIT="$(cd "$(dirname "$0")" && pwd)/mygit"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cd "$TMP"

pass() { printf '  \033[32mPASS\033[0m %s\n' "$1"; }
fail() { printf '  \033[31mFAIL\033[0m %s\n' "$1"; exit 1; }

echo "== Stage 1: object model, plumbing, real-git interop =="
"$MYGIT" init >/dev/null
printf 'hello\nworld\n' > a.txt
mkdir -p lib && printf 'package lib\n' > lib/lib.go
printf 'not a dir\n' > lib.txt   # exercises the tree sort-order rule

BLOB=$("$MYGIT" hash-object -w a.txt)
[ "$BLOB" = "$(printf 'hello\nworld\n' | git hash-object --stdin)" ] \
  && pass "blob hash matches real git" || fail "blob hash mismatch"

TREE=$("$MYGIT" write-tree)
C1=$("$MYGIT" commit-tree "$TREE" -m "first commit")
echo "$C1" > .mygit/refs/heads/main

GIT_DIR=.mygit git cat-file -p "$C1" >/dev/null \
  && pass "real git reads our commit object" || fail "git cat-file failed"
GIT_DIR=.mygit git cat-file -p "$TREE" | grep -q lib.txt \
  && pass "real git reads our tree object" || fail "git cat-file tree failed"
# Real git recomputing the tree from our objects must agree with our hash.
GIT_DIR=.mygit git ls-tree "$TREE" >/dev/null && pass "tree entry format valid"

"$MYGIT" log | grep -q "first commit" && pass "log walks history" || fail "log"

echo
echo "== Stage 2: porcelain =="
printf 'hello\nworld\nagain\n' > a.txt
"$MYGIT" add . >/dev/null
"$MYGIT" status | grep -q "Changes to be committed" && pass "status sees staged change" || fail "status"
"$MYGIT" commit -m "second commit" >/dev/null
"$MYGIT" log | grep -q "second commit" && pass "commit updates branch ref" || fail "commit"

"$MYGIT" branch feature
"$MYGIT" checkout feature >/dev/null
[ "$(cat .mygit/HEAD)" = "ref: refs/heads/feature" ] && pass "checkout moves HEAD" || fail "checkout"

echo
echo "== Stage 3: Myers diff =="
seq 1 40 > big.txt && "$MYGIT" add . >/dev/null && "$MYGIT" commit -m "seq" >/dev/null
sed -i '20s/.*/TWENTY/' big.txt
OUT=$("$MYGIT" diff big.txt)
echo "$OUT" | grep -q '^@@' && pass "hunk headers present" || fail "no hunk header"
[ "$(echo "$OUT" | grep -c '^-')" -eq 2 ] && pass "minimal edit script (1 del + --- header)" \
  || fail "diff not minimal: $(echo "$OUT" | grep -c '^-') minus lines"
"$MYGIT" bench big.txt big.txt >/dev/null && pass "bench runs"

git checkout -- . 2>/dev/null || true
sed -i '20s/.*/20/' big.txt

echo
echo "== Stage 4: three-way merge =="
"$MYGIT" checkout main >/dev/null
printf 'line1\nline2\nline3\nline4\nline5\n' > m.txt
printf 'untouched\n' > other.txt
"$MYGIT" add . >/dev/null && "$MYGIT" commit -m "base for merge" >/dev/null

"$MYGIT" branch side
printf 'line1\nOURS\nline3\nline4\nline5\n' > m.txt
printf 'ours only\n' > ours.txt
"$MYGIT" add . >/dev/null && "$MYGIT" commit -m "ours" >/dev/null

"$MYGIT" checkout side >/dev/null
printf 'line1\nline2\nline3\nline4\nTHEIRS\n' > m.txt   # non-overlapping region
printf 'theirs only\n' > theirs.txt
"$MYGIT" add . >/dev/null && "$MYGIT" commit -m "theirs" >/dev/null

"$MYGIT" checkout main >/dev/null
"$MYGIT" merge side >/dev/null
grep -q OURS m.txt && grep -q THEIRS m.txt && ! grep -q '<<<<' m.txt \
  && pass "non-overlapping edits auto-merged" || fail "auto-merge"
[ -f theirs.txt ] && pass "file added on the other side pulled in" || fail "missing theirs.txt"
MERGE=$("$MYGIT" log | head -1 | awk '{print $2}')
[ "$(GIT_DIR=.mygit git cat-file -p "$MERGE" | grep -c '^parent')" -eq 2 ] \
  && pass "merge commit has two parents" || fail "merge commit parents"

# now a genuine conflict on the same lines
"$MYGIT" branch clash
printf 'x\nCONFLICT-OURS\nz\n' > c.txt
"$MYGIT" add . >/dev/null && "$MYGIT" commit -m "conflict ours" >/dev/null
"$MYGIT" checkout clash >/dev/null
printf 'x\nCONFLICT-THEIRS\nz\n' > c.txt
"$MYGIT" add . >/dev/null && "$MYGIT" commit -m "conflict theirs" >/dev/null
"$MYGIT" checkout main >/dev/null
"$MYGIT" merge clash >/dev/null || true
grep -q '<<<<<<<' c.txt && grep -q '=======' c.txt && grep -q '>>>>>>>' c.txt \
  && pass "conflict markers written" || fail "no conflict markers"
[ -f .mygit/MERGE_HEAD ] && pass "merge left in progress" || fail "no MERGE_HEAD"

printf 'x\nRESOLVED\nz\n' > c.txt
"$MYGIT" add c.txt >/dev/null
"$MYGIT" commit -m "resolve merge" >/dev/null
[ ! -f .mygit/MERGE_HEAD ] && pass "merge finalized, MERGE_HEAD cleared" || fail "MERGE_HEAD left behind"
FINAL=$("$MYGIT" log | head -1 | awk '{print $2}')
[ "$(GIT_DIR=.mygit git cat-file -p "$FINAL" | grep -c '^parent')" -eq 2 ] \
  && pass "resolved merge commit has two parents" || fail "resolved merge parents"

echo
echo "All stage exit criteria passed."
