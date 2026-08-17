// commit.cpp — commit objects and the ref/HEAD layer.

#include "mygit.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace mygit {
namespace {

std::string envOr(const char* key, const char* def) {
    const char* v = std::getenv(key);
    return (v && *v) ? std::string(v) : std::string(def);
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::vector<std::string> fields(const std::string& s) {
    std::istringstream ss(s);
    std::vector<std::string> out;
    std::string tok;
    while (ss >> tok) out.push_back(tok);
    return out;
}

}  // namespace

std::string identity() {
    std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char tz[8];
    std::strftime(tz, sizeof(tz), "%z", &local);
    return envOr("MYGIT_AUTHOR_NAME", "MyGit User") + " <" +
           envOr("MYGIT_AUTHOR_EMAIL", "mygit@example.com") + "> " +
           std::to_string(int64_t(now)) + " " + tz;
}

std::string writeCommit(const std::string& tree, const std::vector<std::string>& parents,
                        const std::string& message) {
    std::ostringstream buf;
    buf << "tree " << tree << "\n";
    for (const auto& p : parents) buf << "parent " << p << "\n";
    std::string id = identity();
    buf << "author " << id << "\n";
    buf << "committer " << id << "\n\n";

    std::string msg = message;
    while (!msg.empty() && msg.back() == '\n') msg.pop_back();
    buf << msg << "\n";
    return writeObject("commit", buf.str());
}

Commit parseCommit(const std::string& hash) {
    Object obj = readObject(hash);
    if (obj.type != "commit")
        throw std::runtime_error(hash + " is a " + obj.type + ", not a commit");

    Commit c;
    c.hash = resolveObject(hash);
    size_t split = obj.content.find("\n\n");
    std::string header = obj.content;
    if (split != std::string::npos) {
        header = obj.content.substr(0, split);
        c.message = obj.content.substr(split + 2);
    }
    std::istringstream hs(header);
    std::string line;
    while (std::getline(hs, line)) {
        if (line.rfind("tree ", 0) == 0) c.tree = line.substr(5);
        else if (line.rfind("parent ", 0) == 0) c.parents.push_back(line.substr(7));
        else if (line.rfind("author ", 0) == 0) c.author = line.substr(7);
        else if (line.rfind("committer ", 0) == 0) c.committer = line.substr(10);
    }
    return c;
}

int64_t identTimestamp(const std::string& ident) {
    auto f = fields(ident);
    if (f.size() < 2) return 0;
    try {
        return std::stoll(f[f.size() - 2]);
    } catch (...) {
        return 0;
    }
}

void formatIdent(const std::string& ident, std::string& who, std::string& when) {
    auto f = fields(ident);
    if (f.size() < 2) {
        who = ident;
        when = "";
        return;
    }
    std::string tz = f.back();
    int64_t secs = identTimestamp(ident);

    who.clear();
    for (size_t i = 0; i + 2 < f.size(); ++i) {
        if (i) who += " ";
        who += f[i];
    }

    // Render in the commit's own recorded zone rather than the reader's.
    int sign = (tz.size() == 5 && tz[0] == '-') ? -1 : 1;
    int offH = tz.size() == 5 ? std::stoi(tz.substr(1, 2)) : 0;
    int offM = tz.size() == 5 ? std::stoi(tz.substr(3, 2)) : 0;
    std::time_t shifted = std::time_t(secs + sign * (offH * 3600 + offM * 60));
    std::tm utc{};
    gmtime_r(&shifted, &utc);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%a %b %e %H:%M:%S %Y ", &utc);
    when = std::string(buf) + tz;
}

// ---------- refs ----------

std::string readHEAD() {
    auto s = readFileIfExists((fs::path(repoDir()) / "HEAD").string());
    if (!s) throw std::runtime_error("HEAD is missing");
    return trim(*s);
}

std::string currentBranch() {
    std::string head = readHEAD();
    if (head.rfind("ref: ", 0) == 0) return trim(head.substr(5));
    return "";  // detached
}

std::string readRef(const std::string& ref) {
    auto s = readFileIfExists((fs::path(repoDir()) / fs::path(ref)).string());
    if (!s) return "";  // unborn branch
    return trim(*s);
}

std::string resolveHEAD() {
    std::string branch = currentBranch();
    if (branch.empty()) return readHEAD();
    return readRef(branch);
}

void updateRef(const std::string& ref, const std::string& hash) {
    writeFileAtomic((fs::path(repoDir()) / fs::path(ref)).string(), hash + "\n");
}

void setHEAD(const std::string& content) {
    writeFileAtomic((fs::path(repoDir()) / "HEAD").string(), content + "\n");
}

std::string resolveRevision(const std::string& revIn) {
    std::string rev = trim(revIn);
    if (rev.empty() || rev == "HEAD") {
        std::string h = resolveHEAD();
        if (h.empty()) throw std::runtime_error("HEAD does not point at a commit yet");
        return h;
    }
    std::string h = readRef("refs/heads/" + rev);
    if (!h.empty()) return h;
    return resolveObject(rev);
}

std::vector<std::string> listBranches() {
    std::vector<std::string> out;
    fs::path dir = fs::path(repoDir()) / "refs" / "heads";
    if (!fs::is_directory(dir)) return out;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.is_regular_file()) out.push_back(e.path().filename().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string shortHash(const std::string& h) { return h.size() > 7 ? h.substr(0, 7) : h; }

}  // namespace mygit
