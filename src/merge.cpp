// merge.cpp — merge base computation and three-way merge.

#include "mygit.hpp"

#include <algorithm>
#include <stdexcept>

namespace mygit {

std::set<std::string> ancestors(const std::string& hash) {
    std::set<std::string> seen;
    std::vector<std::string> stack{hash};
    while (!stack.empty()) {
        std::string h = stack.back();
        stack.pop_back();
        if (h.empty() || seen.count(h)) continue;
        seen.insert(h);
        for (const auto& p : parseCommit(h).parents) stack.push_back(p);
    }
    return seen;
}

bool isAncestor(const std::string& maybeAncestor, const std::string& of) {
    return ancestors(of).count(maybeAncestor) > 0;
}

// mergeBase returns a lowest common ancestor of two commits.
//
// NOTE: a commit DAG can have several equally-low common ancestors (criss-cross
// merges). Real Git recursively merges them into a virtual base (-s recursive);
// we take the common set, discard any candidate that is an ancestor of another,
// and return the lexicographically smallest of what remains. See PROGRESS.md.
std::string mergeBase(const std::string& a, const std::string& b) {
    std::set<std::string> ancA = ancestors(a), ancB = ancestors(b);
    std::vector<std::string> common;
    for (const auto& h : ancA)
        if (ancB.count(h)) common.push_back(h);
    if (common.empty()) return "";  // unrelated histories

    std::set<std::string> commonSet(common.begin(), common.end());
    std::set<std::string> dominated;
    for (const auto& h : common) {
        for (const auto& p : ancestors(h)) {
            if (p != h && commonSet.count(p)) dominated.insert(p);
        }
    }
    std::vector<std::string> best;
    for (const auto& h : common)
        if (!dominated.count(h)) best.push_back(h);
    if (best.empty()) best = common;
    std::sort(best.begin(), best.end());
    return best.front();
}

// editsFromDiff converts a base->side diff into replacements anchored to BASE
// line numbers. Anchoring both sides to the same coordinate system is what makes
// "did these two changes touch the same region?" a well-defined question.
std::vector<Edit> editsFromDiff(const std::vector<Op>& ops) {
    std::vector<Edit> edits;
    bool inEdit = false;
    int basePos = 0;
    for (const auto& o : ops) {
        switch (o.kind) {
            case OpKind::Eq:
                inEdit = false;
                ++basePos;
                break;
            case OpKind::Del:
                if (!inEdit) {
                    edits.push_back(Edit{basePos, basePos, {}});
                    inEdit = true;
                }
                ++basePos;
                edits.back().end = basePos;
                break;
            case OpKind::Ins:
                if (!inEdit) {
                    edits.push_back(Edit{basePos, basePos, {}});
                    inEdit = true;
                }
                edits.back().lines.push_back(o.text);
                break;
        }
    }
    return edits;
}

namespace {

bool sameEdit(const Edit& x, const Edit& y) {
    return x.start == y.start && x.end == y.end && x.lines == y.lines;
}

// applyEdits renders base[start,end) with every edit inside that window applied.
Lines applyEdits(const Lines& base, const std::vector<Edit>& edits, int start, int end) {
    Lines out;
    int pos = start;
    for (const auto& e : edits) {
        if (e.end <= start || e.start >= end) continue;
        if (e.start > pos) out.insert(out.end(), base.begin() + pos, base.begin() + e.start);
        out.insert(out.end(), e.lines.begin(), e.lines.end());
        pos = e.end;
    }
    if (pos < end) out.insert(out.end(), base.begin() + pos, base.begin() + end);
    return out;
}

Lines mergeLines(const Lines& base, const Lines& ours, const Lines& theirs,
                 const std::string& ourLabel, const std::string& theirLabel, bool& conflicted) {
    std::vector<Edit> ourEdits = editsFromDiff(myersDiff(base, ours));
    std::vector<Edit> theirEdits = editsFromDiff(myersDiff(base, theirs));

    Lines out;
    conflicted = false;
    int pos = 0;
    size_t i = 0, j = 0;

    while (i < ourEdits.size() || j < theirEdits.size()) {
        const Edit* o = i < ourEdits.size() ? &ourEdits[i] : nullptr;
        const Edit* t = j < theirEdits.size() ? &theirEdits[j] : nullptr;

        // Only one side left, or the next two edits don't overlap: apply the earlier one.
        if (!t || (o && o->end <= t->start && o->start < t->start)) {
            out.insert(out.end(), base.begin() + pos, base.begin() + o->start);
            out.insert(out.end(), o->lines.begin(), o->lines.end());
            pos = o->end;
            ++i;
            continue;
        }
        if (!o || (t && t->end <= o->start && t->start < o->start)) {
            out.insert(out.end(), base.begin() + pos, base.begin() + t->start);
            out.insert(out.end(), t->lines.begin(), t->lines.end());
            pos = t->end;
            ++j;
            continue;
        }

        // Overlapping. Identical edits on both sides are not a conflict.
        if (sameEdit(*o, *t)) {
            out.insert(out.end(), base.begin() + pos, base.begin() + o->start);
            out.insert(out.end(), o->lines.begin(), o->lines.end());
            pos = o->end;
            ++i;
            ++j;
            continue;
        }

        // Real conflict: greedily absorb every edit overlapping the region.
        int start = std::min(o->start, t->start);
        int end = std::max(o->end, t->end);
        bool grew = true;
        while (grew) {
            grew = false;
            while (i < ourEdits.size() && ourEdits[i].start <= end) {
                if (ourEdits[i].end > end) { end = ourEdits[i].end; grew = true; }
                ++i;
            }
            while (j < theirEdits.size() && theirEdits[j].start <= end) {
                if (theirEdits[j].end > end) { end = theirEdits[j].end; grew = true; }
                ++j;
            }
        }
        Lines ourChunk = applyEdits(base, ourEdits, start, end);
        Lines theirChunk = applyEdits(base, theirEdits, start, end);

        out.insert(out.end(), base.begin() + pos, base.begin() + start);
        out.push_back("<<<<<<< " + ourLabel);
        out.insert(out.end(), ourChunk.begin(), ourChunk.end());
        out.push_back("=======");
        out.insert(out.end(), theirChunk.begin(), theirChunk.end());
        out.push_back(">>>>>>> " + theirLabel);
        pos = end;
        conflicted = true;
    }
    out.insert(out.end(), base.begin() + pos, base.end());
    return out;
}

}  // namespace

std::string mergeText(const std::string& base, const std::string& ours, const std::string& theirs,
                      const std::string& ourLabel, const std::string& theirLabel,
                      bool& conflicted) {
    Lines merged = mergeLines(splitLines(base), splitLines(ours), splitLines(theirs), ourLabel,
                              theirLabel, conflicted);
    std::string out;
    for (const auto& l : merged) {
        out += l;
        out += "\n";
    }
    return out;
}

std::string blobText(const std::string& hash) {
    if (hash.empty()) return "";
    Object obj = readObject(hash);
    if (obj.type != "blob") throw std::runtime_error(hash + " is a " + obj.type + ", not a blob");
    return obj.content;
}

}  // namespace mygit
