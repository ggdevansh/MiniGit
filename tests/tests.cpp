// tests.cpp — unit tests for the pure algorithmic pieces. No framework needed.

#include "mygit.hpp"

#include <cstdlib>
#include <iostream>
#include <random>
#include <string>

using namespace mygit;

namespace {

int failures = 0;

void check(bool cond, const std::string& what) {
    if (cond) {
        std::cout << "  PASS " << what << "\n";
    } else {
        std::cout << "  FAIL " << what << "\n";
        ++failures;
    }
}

std::string join(const Lines& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += "|";
        out += v[i];
    }
    return out;
}

// Applying an edit script to `a` must reproduce `b` — the invariant every diff
// algorithm has to satisfy.
Lines applyOps(const std::vector<Op>& ops) {
    Lines out;
    for (const auto& o : ops)
        if (o.kind != OpKind::Del) out.push_back(o.text);
    return out;
}

void testMyersMatchesLcs() {
    std::mt19937 rng(7);
    std::uniform_int_distribution<int> lenD(0, 24), valD(0, 5);
    bool lengthsAgree = true, reconstructs = true;

    for (int trial = 0; trial < 300; ++trial) {
        Lines a(size_t(lenD(rng))), b(size_t(lenD(rng)));
        for (auto& s : a) s = std::to_string(valD(rng));
        for (auto& s : b) s = std::to_string(valD(rng));

        auto m = myersDiff(a, b);
        auto l = naiveLcsDiff(a, b);
        if (editCount(m) != editCount(l)) lengthsAgree = false;
        if (join(applyOps(m)) != join(b)) reconstructs = false;
    }
    // Both algorithms are minimal by construction, so they must always agree on
    // the edit distance. This is the strongest cheap check on the Myers code.
    check(lengthsAgree, "myers and LCS agree on minimal edit distance (300 random pairs)");
    check(reconstructs, "myers edit script reconstructs b from a");
}

void testMyersEdgeCases() {
    std::vector<std::pair<Lines, Lines>> cases = {
        {{}, {}},
        {{}, {"a"}},
        {{"a"}, {}},
        {{"a", "b"}, {"a", "b"}},
        {{"a", "b", "c"}, {"c", "b", "a"}},
    };
    bool ok = true;
    for (const auto& [a, b] : cases)
        if (join(applyOps(myersDiff(a, b))) != join(b)) ok = false;
    check(ok, "myers handles empty / identical / reversed inputs");
}

void testThreeWayMerge() {
    std::string base = "1\n2\n3\n4\n5\n";
    bool conflicted = false;

    std::string got = mergeText(base, "1\nOURS\n3\n4\n5\n", "1\n2\n3\n4\nTHEIRS\n", "ours",
                                "theirs", conflicted);
    check(!conflicted && got == "1\nOURS\n3\n4\nTHEIRS\n",
          "non-overlapping edits auto-merge");

    got = mergeText(base, "1\nA\n3\n4\n5\n", "1\nB\n3\n4\n5\n", "ours", "theirs", conflicted);
    bool markers = conflicted && got.find("<<<<<<< ours") != std::string::npos &&
                   got.find("=======") != std::string::npos &&
                   got.find(">>>>>>> theirs") != std::string::npos &&
                   got.find("A") != std::string::npos && got.find("B") != std::string::npos;
    check(markers, "same-region edits produce conflict markers");

    mergeText(base, "1\nX\n3\n4\n5\n", "1\nX\n3\n4\n5\n", "o", "t", conflicted);
    check(!conflicted, "identical edits on both sides are not a conflict");

    got = mergeText(base, base, "9\n2\n3\n4\n5\n", "o", "t", conflicted);
    check(!conflicted && got == "9\n2\n3\n4\n5\n", "one-sided change is taken wholesale");
}

void testTreeSortOrder() {
    // "lib" as a directory sorts AFTER "lib.txt", because Git compares it as
    // "lib/" and '/' (0x2F) > '.' (0x2E).
    std::vector<TreeEntry> entries = {
        {kModeTree, "lib", std::string(40, 'a')},
        {kModeFile, "lib.txt", std::string(40, 'b')},
    };
    auto parsed = parseTree(serializeTree(entries));
    check(parsed.size() == 2 && parsed[0].name == "lib.txt" && parsed[1].name == "lib",
          "tree entries use Git's directory-as-'name/' sort order");
}

void testHashes() {
    // Known-answer tests against real git:
    //   printf '' | git hash-object --stdin
    //   printf 'hello\n' | git hash-object --stdin
    check(sha1Hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d", "SHA-1 known-answer");
    check(objectId("blob", "") == "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391", "empty blob id");
    check(objectId("blob", "hello\n") == "ce013625030ba8dba906f756967f9e9ca394464a",
          "blob id matches git hash-object");
}

void testSplitLines() {
    check(splitLines("a\nb\n").size() == 2, "trailing newline does not add a phantom line");
    check(splitLines("a\nb").size() == 2, "missing trailing newline still yields 2 lines");
    check(splitLines("").empty(), "empty input yields no lines");
}

}  // namespace

int main() {
    std::cout << "unit tests\n";
    testHashes();
    testSplitLines();
    testMyersMatchesLcs();
    testMyersEdgeCases();
    testThreeWayMerge();
    testTreeSortOrder();

    if (failures) {
        std::cout << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all unit tests passed\n";
    return 0;
}
