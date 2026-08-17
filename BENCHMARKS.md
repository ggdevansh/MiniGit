# Myers vs. naive LCS diff

Reproduce with `./mygit bench [--myers-only] <fileA> <fileB>`.

Inputs: synthetic files of N lines where ~1% of lines are modified and ~0.5% deleted,
so the true edit distance D grows with N but stays small relative to N·M.
Measured single-threaded, g++ 13.3 `-O2`, Linux x86-64.

| N (lines) | edits (Myers) | edits (LCS) | Myers | LCS | LCS DP cells |
|---|---|---|---|---|---|
| 500    | 12   | 12   | 0.09 ms | 1.1 ms  | 2.5 × 10⁵ |
| 2,000  | 50   | 50   | 0.84 ms | 16.6 ms | 4.0 × 10⁶ |
| 10,000 | 250  | 250  | 18 ms   | 1.56 s  | 1.0 × 10⁸ |
| 50,000 | 1238 | —    | 2.97 s  | **OOM-killed** | 2.5 × 10⁹ |

## The point of this table

**The edit-script sizes are identical, and that is expected.** Both algorithms
produce a *minimal* edit script — they solve the same optimisation problem. Anyone
claiming Myers produces "smaller diffs" than an LCS DP is wrong. What Myers buys is
complexity:

- Naive LCS is **O(N·M) time and O(N·M) space**. At 50k lines the DP table is
  2.5 billion `int` cells (~10 GB); the process is killed before it finishes.
- Myers is **O((N+M)·D) time and O(N+M) space** per round, where D is the edit
  distance. It stores one array `V` of furthest-reaching x values per diagonal
  (plus the saved trace for backtracking), never a full table.

Real diffs are *similar* files, so D ≪ N — exactly the regime where Myers wins. The
10,000-line row is the clean illustration: same answer, ~85× faster, and linear
rather than quadratic memory.

## Where Myers degrades

Myers is O(N·D), so its worst case is two files with *nothing* in common
(D ≈ N+M), where it degenerates to O(N²) — no better than the DP in time, though
still far better in space. The 50k row shows this creeping in: D rose to 1238 and
runtime grew superlinearly. Real Git mitigates it with Myers' linear-space
divide-and-conquer refinement (§4b of the paper) plus heuristics that bail out to a
coarse diff when D gets large. Neither is implemented here; that is the natural next
optimisation.

## Note on the C++ vs Go builds

Both implementations in this repo produce byte-identical objects and identical edit
scripts. The C++ build is roughly 2× faster on the LCS baseline and ~2× on Myers at
10k lines, mostly from `-O2` and the absence of bounds-checked slice growth; the
asymptotic story — the only thing this benchmark is arguing about — is unchanged.
