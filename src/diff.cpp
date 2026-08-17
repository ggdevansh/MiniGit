// diff.cpp — the diff engine.

#include "mygit.hpp"

#include <algorithm>
#include <sstream>

namespace mygit {

Lines splitLines(const std::string& s) {
    Lines out;
    if (s.empty()) return out;
    size_t start = 0;
    while (start <= s.size()) {
        size_t nl = s.find('\n', start);
        if (nl == std::string::npos) {
            out.push_back(s.substr(start));  // final line without a trailing newline
            break;
        }
        out.push_back(s.substr(start, nl - start));
        start = nl + 1;
        if (start == s.size()) break;  // trailing newline: don't emit a phantom empty line
    }
    return out;
}

namespace {

// backtrack walks the saved V arrays in reverse to reconstruct the edit script.
std::vector<Op> backtrack(const Lines& a, const Lines& b,
                          const std::vector<std::vector<int>>& trace, int offset) {
    int x = int(a.size()), y = int(b.size());
    std::vector<Op> rev;

    for (int d = int(trace.size()) - 1; d >= 0; --d) {
        const std::vector<int>& v = trace[d];
        int k = x - y;

        int prevK;
        if (k == -d || (k != d && v[k - 1 + offset] < v[k + 1 + offset])) prevK = k + 1;
        else prevK = k - 1;

        int prevX = v[prevK + offset];
        int prevY = prevX - prevK;

        while (x > prevX && y > prevY) {  // undo the snake (diagonal matches)
            --x;
            --y;
            rev.push_back(Op{OpKind::Eq, a[x], x, y});
        }
        if (d == 0) break;
        if (x > prevX) {
            --x;
            rev.push_back(Op{OpKind::Del, a[x], x, -1});
        } else {
            --y;
            rev.push_back(Op{OpKind::Ins, b[y], -1, y});
        }
    }
    std::reverse(rev.begin(), rev.end());
    return rev;
}

}  // namespace

// myersDiff implements Myers' greedy O(ND) algorithm (Myers 1986, "An O(ND)
// Difference Algorithm and Its Variations").
//
// Model the diff as a walk through an edit graph whose x-axis is `a` and y-axis
// is `b`: a horizontal move deletes from a, a vertical move inserts from b, and a
// diagonal move is a free match. We want the path (0,0) -> (N,M) with the fewest
// non-diagonal moves, D.
//
// For each D we track, for every diagonal k = x - y, the furthest x reachable in
// exactly D edits (the array V). Each round extends V by one edit, then "snakes"
// down the diagonal while lines match. The first D that reaches (N,M) is the
// minimal edit distance: O(D) rounds over O(D) diagonals => O((N+M)D) time and,
// critically, O(N+M) space per round. Saving V per round lets us backtrack.
std::vector<Op> myersDiff(const Lines& a, const Lines& b) {
    int n = int(a.size()), m = int(b.size());
    int maxD = n + m;
    if (maxD == 0) return {};

    int offset = maxD;
    std::vector<int> v(size_t(2 * maxD + 1), 0);
    std::vector<std::vector<int>> trace;
    trace.reserve(size_t(maxD) + 1);

    for (int d = 0; d <= maxD; ++d) {
        trace.push_back(v);
        for (int k = -d; k <= d; k += 2) {
            int x;
            // Did we arrive on this diagonal by moving down (insert, from k+1)
            // or right (delete, from k-1)? Take whichever reaches further.
            if (k == -d || (k != d && v[k - 1 + offset] < v[k + 1 + offset])) x = v[k + 1 + offset];
            else x = v[k - 1 + offset] + 1;

            int y = x - k;
            while (x < n && y < m && a[x] == b[y]) {  // the snake: free diagonal moves
                ++x;
                ++y;
            }
            v[k + offset] = x;
            if (x >= n && y >= m) return backtrack(a, b, trace, offset);
        }
    }
    return {};  // unreachable: D never exceeds N+M
}

// naiveLcsDiff is the textbook O(N*M) time and space DP. It is kept only as a
// benchmark baseline and as a correctness oracle for the Myers implementation.
std::vector<Op> naiveLcsDiff(const Lines& a, const Lines& b) {
    size_t n = a.size(), m = b.size();
    std::vector<std::vector<int>> dp(n + 1, std::vector<int>(m + 1, 0));
    for (size_t i = n; i-- > 0;) {
        for (size_t j = m; j-- > 0;) {
            if (a[i] == b[j]) dp[i][j] = dp[i + 1][j + 1] + 1;
            else dp[i][j] = std::max(dp[i + 1][j], dp[i][j + 1]);
        }
    }
    std::vector<Op> ops;
    size_t i = 0, j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) {
            ops.push_back(Op{OpKind::Eq, a[i], int(i), int(j)});
            ++i;
            ++j;
        } else if (dp[i + 1][j] >= dp[i][j + 1]) {
            ops.push_back(Op{OpKind::Del, a[i], int(i), -1});
            ++i;
        } else {
            ops.push_back(Op{OpKind::Ins, b[j], -1, int(j)});
            ++j;
        }
    }
    for (; i < n; ++i) ops.push_back(Op{OpKind::Del, a[i], int(i), -1});
    for (; j < m; ++j) ops.push_back(Op{OpKind::Ins, b[j], -1, int(j)});
    return ops;
}

int editCount(const std::vector<Op>& ops) {
    int n = 0;
    for (const auto& o : ops)
        if (o.kind != OpKind::Eq) ++n;
    return n;
}

std::string unifiedDiff(const std::string& pathA, const std::string& pathB,
                        const std::vector<Op>& ops, int context) {
    if (editCount(ops) == 0) return "";

    // Keep every edit plus `context` equal lines around it.
    std::vector<bool> keep(ops.size(), false);
    for (size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].kind == OpKind::Eq) continue;
        size_t lo = (i >= size_t(context)) ? i - context : 0;
        size_t hi = std::min(ops.size() - 1, i + size_t(context));
        for (size_t j = lo; j <= hi; ++j) keep[j] = true;
    }

    std::ostringstream out;
    out << "--- a/" << pathA << "\n+++ b/" << pathB << "\n";

    size_t i = 0;
    while (i < ops.size()) {
        if (!keep[i]) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < ops.size() && keep[j]) ++j;

        int aStart = 0, bStart = 0, aLen = 0, bLen = 0;
        bool aSet = false, bSet = false;
        for (size_t k = i; k < j; ++k) {
            if (ops[k].aIdx >= 0) {
                if (!aSet) { aStart = ops[k].aIdx; aSet = true; }
                ++aLen;
            }
            if (ops[k].bIdx >= 0) {
                if (!bSet) { bStart = ops[k].bIdx; bSet = true; }
                ++bLen;
            }
        }
        // Unified diff line numbers are 1-based; an empty side is reported at 0.
        out << "@@ -" << (aLen ? aStart + 1 : aStart) << "," << aLen << " +"
            << (bLen ? bStart + 1 : bStart) << "," << bLen << " @@\n";
        for (size_t k = i; k < j; ++k) {
            char sigil = ops[k].kind == OpKind::Eq ? ' ' : (ops[k].kind == OpKind::Del ? '-' : '+');
            out << sigil << ops[k].text << "\n";
        }
        i = j;
    }
    return out.str();
}

std::string diffText(const std::string& pathA, const std::string& pathB, const std::string& a,
                     const std::string& b) {
    Lines la = splitLines(a), lb = splitLines(b);
    return unifiedDiff(pathA, pathB, myersDiff(la, lb), 3);
}

}  // namespace mygit
