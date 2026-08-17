// object.cpp — the content-addressable object store.

#include "mygit.hpp"

#include <zlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace mygit {

std::string repoDir() {
    fs::path dir = fs::current_path();
    while (true) {
        fs::path candidate = dir / kRepoDirName;
        if (fs::is_directory(candidate)) return candidate.string();
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    throw std::runtime_error(std::string("not a ") + kRepoDirName +
                             " repository (or any parent directory)");
}

std::string workTree() { return fs::path(repoDir()).parent_path().string(); }

namespace {
// Git's framing: "<type> <length>\0<content>". Byte-exactness here is what lets
// real git read objects we write. Note the embedded NUL — this cannot be built
// with plain string concatenation of a C literal.
std::string framed(const std::string& type, const std::string& content) {
    std::string s = type + " " + std::to_string(content.size());
    s.push_back('\0');
    s += content;
    return s;
}
}  // namespace

std::string objectId(const std::string& type, const std::string& content) {
    return sha1Hex(framed(type, content));
}

std::string zlibCompress(const std::string& in) {
    uLongf bound = compressBound(in.size());
    std::string out(bound, '\0');
    int rc = compress2(reinterpret_cast<Bytef*>(out.data()), &bound,
                       reinterpret_cast<const Bytef*>(in.data()), in.size(),
                       Z_DEFAULT_COMPRESSION);
    if (rc != Z_OK) throw std::runtime_error("zlib compress failed");
    out.resize(bound);
    return out;
}

std::string zlibDecompress(const std::string& in) {
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) throw std::runtime_error("zlib init failed");
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    zs.avail_in = uInt(in.size());

    std::string out;
    char buf[65536];
    int rc;
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END) {
            inflateEnd(&zs);
            throw std::runtime_error("zlib inflate failed (corrupt object?)");
        }
        out.append(buf, sizeof(buf) - zs.avail_out);
    } while (rc != Z_STREAM_END);
    inflateEnd(&zs);
    return out;
}

std::string readFileOrThrow(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::optional<std::string> readFileIfExists(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::nullopt;
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void writeFileAtomic(const std::string& path, const std::string& data, bool exec) {
    fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path());
    fs::path tmp = p.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("cannot write " + path);
        f.write(data.data(), std::streamsize(data.size()));
    }
    fs::rename(tmp, p);
    fs::permissions(p,
                    exec ? fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                               fs::perms::others_read | fs::perms::others_exec
                         : fs::perms::owner_read | fs::perms::owner_write |
                               fs::perms::group_read | fs::perms::others_read,
                    fs::perm_options::replace);
}

std::string writeObject(const std::string& type, const std::string& content) {
    std::string id = objectId(type, content);
    fs::path dir = fs::path(repoDir()) / "objects" / id.substr(0, 2);
    fs::path path = dir / id.substr(2);
    if (fs::exists(path)) return id;  // dedup: identical content is one object
    fs::create_directories(dir);
    writeFileAtomic(path.string(), zlibCompress(framed(type, content)));
    return id;
}

std::string resolveObject(const std::string& prefixIn) {
    std::string prefix = prefixIn;
    prefix.erase(0, prefix.find_first_not_of(" \t\n\r"));
    if (auto e = prefix.find_last_not_of(" \t\n\r"); e != std::string::npos) prefix.erase(e + 1);
    std::transform(prefix.begin(), prefix.end(), prefix.begin(), ::tolower);

    if (prefix.size() == 40) return prefix;
    if (prefix.size() < 4) throw std::runtime_error("object name too short: " + prefix);

    fs::path dir = fs::path(repoDir()) / "objects" / prefix.substr(0, 2);
    if (!fs::is_directory(dir)) throw std::runtime_error("object not found: " + prefix);

    std::string rest = prefix.substr(2);
    std::vector<std::string> matches;
    for (const auto& e : fs::directory_iterator(dir)) {
        std::string name = e.path().filename().string();
        if (name.rfind(rest, 0) == 0) matches.push_back(prefix.substr(0, 2) + name);
    }
    if (matches.empty()) throw std::runtime_error("object not found: " + prefix);
    if (matches.size() > 1) throw std::runtime_error("ambiguous object name: " + prefix);
    return matches[0];
}

Object readObject(const std::string& id) {
    std::string full = resolveObject(id);
    fs::path path = fs::path(repoDir()) / "objects" / full.substr(0, 2) / full.substr(2);
    auto raw = readFileIfExists(path.string());
    if (!raw) throw std::runtime_error("object not found: " + id);

    std::string data = zlibDecompress(*raw);
    size_t nul = data.find('\0');
    if (nul == std::string::npos)
        throw std::runtime_error("malformed object " + full + ": no header terminator");

    std::string header = data.substr(0, nul);
    size_t sp = header.find(' ');
    if (sp == std::string::npos) throw std::runtime_error("malformed object header: " + header);

    return Object{header.substr(0, sp), data.substr(nul + 1)};
}

}  // namespace mygit
