#include "ohm/Delta.h"

#include "ohm/Json.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace {
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string toUtf8(const fs::path& p, bool generic = false)
{
    const std::u8string s = generic ? p.generic_u8string() : p.u8string();
    return std::string(s.begin(), s.end());
}
} // namespace

namespace ohm {

// ---------------------------------------------------------------- SHA-256

namespace {

class Sha256 {
public:
    Sha256() { reset(); }
    void reset()
    {
        h = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        used = 0;
        total = 0;
    }
    void update(const uint8_t* p, size_t n)
    {
        total += n;
        while (n > 0) {
            const size_t take = std::min(n, size_t(64) - used);
            std::memcpy(buf + used, p, take);
            used += take;
            p += take;
            n -= take;
            if (used == 64) { block(buf); used = 0; }
        }
    }
    std::string hex()
    {
        const uint64_t bits = total * 8;
        const uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (used != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
        update(len, 8);
        static const char* digits = "0123456789abcdef";
        std::string s;
        for (uint32_t v : h)
            for (int i = 28; i >= 0; i -= 4) s += digits[(v >> i) & 15];
        return s;
    }

private:
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void block(const uint8_t* p)
    {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) | (uint32_t(p[4 * i + 2]) << 8) | uint32_t(p[4 * i + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::array<uint32_t, 8> h {};
    uint8_t buf[64] {};
    size_t used = 0;
    uint64_t total = 0;
};

bool readAll(const fs::path& p, std::vector<uint8_t>& out)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const auto n = static_cast<std::streamoff>(in.tellg());
    if (n < 0) return false;
    in.seekg(0);
    out.resize(static_cast<size_t>(n));
    return n == 0 || static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), n));
}

bool writeAll(const fs::path& p, const uint8_t* data, size_t n)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    return out && (n == 0 || out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(n))) && out.flush();
}

// ---------------------------------------------------------------- byte deltas

constexpr size_t kBlock = 32;
constexpr const char kByteMagic[] = "OHMBD1";

void putVarint(std::vector<uint8_t>& o, uint64_t v)
{
    while (v >= 0x80) { o.push_back(static_cast<uint8_t>(v | 0x80)); v >>= 7; }
    o.push_back(static_cast<uint8_t>(v));
}
bool getVarint(const std::vector<uint8_t>& d, size_t& i, uint64_t& v)
{
    v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (i >= d.size()) return false;
        const uint8_t b = d[i++];
        v |= uint64_t(b & 0x7f) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

struct Rolling {
    uint32_t a = 0, b = 0;
    void init(const uint8_t* p)
    {
        a = b = 0;
        for (size_t i = 0; i < kBlock; ++i) { a += p[i]; b += static_cast<uint32_t>(kBlock - i) * p[i]; }
    }
    void roll(uint8_t out, uint8_t in)
    {
        a = a - out + in;
        b = b - static_cast<uint32_t>(kBlock) * out + a;
    }
    uint32_t hash() const { return (a & 0xffffu) | (b << 16); }
};

} // namespace

std::string sha256Hex(const void* data, size_t size)
{
    Sha256 s;
    s.update(static_cast<const uint8_t*>(data), size);
    return s.hex();
}

std::string sha256File(const std::string& path)
{
    std::ifstream in(fromUtf8(path), std::ios::binary);
    if (!in) return {};
    Sha256 s;
    std::vector<char> buf(1 << 16);
    while (in) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = in.gcount();
        if (n > 0) s.update(reinterpret_cast<const uint8_t*>(buf.data()), static_cast<size_t>(n));
    }
    return s.hex();
}

std::vector<uint8_t> makeByteDelta(const std::vector<uint8_t>& oldData, const std::vector<uint8_t>& newData)
{
    std::vector<uint8_t> out(kByteMagic, kByteMagic + 6);
    putVarint(out, oldData.size());
    putVarint(out, newData.size());
    // Index the old data's aligned blocks.
    std::unordered_map<uint32_t, std::vector<uint32_t>> index;
    std::vector<uint64_t> seen((1u << 22) / 64, 0); // a 4-Mbit filter in front of the map
    if (oldData.size() >= kBlock) {
        index.reserve(oldData.size() / kBlock);
        Rolling r;
        for (size_t off = 0; off + kBlock <= oldData.size(); off += kBlock) {
            r.init(oldData.data() + off);
            auto& list = index[r.hash()];
            if (list.size() < 8) list.push_back(static_cast<uint32_t>(off));
            const uint32_t f = r.hash() & ((1u << 22) - 1);
            seen[f >> 6] |= uint64_t(1) << (f & 63);
        }
    }
    size_t literal = 0, i = 0;
    uint64_t lastCopyEnd = 0;
    auto flushLiteral = [&](size_t upTo) {
        if (upTo <= literal) return;
        out.push_back(1);
        putVarint(out, upTo - literal);
        out.insert(out.end(), newData.begin() + static_cast<long>(literal), newData.begin() + static_cast<long>(upTo));
    };
    const size_t n = newData.size();
    Rolling r;
    bool rollingValid = false;
    while (i + kBlock <= n && !index.empty()) {
        // The block right after the last copy usually continues it (fast path).
        size_t bestOff = 0, bestLen = 0;
        auto tryOff = [&](size_t off) {
            if (off + kBlock > oldData.size() || std::memcmp(oldData.data() + off, newData.data() + i, kBlock) != 0) return;
            size_t len = kBlock;
            while (i + len < n && off + len < oldData.size() && oldData[off + len] == newData[i + len]) ++len;
            if (len > bestLen) { bestLen = len; bestOff = off; }
        };
        if (lastCopyEnd > 0) tryOff(static_cast<size_t>(lastCopyEnd));
        if (bestLen == 0) {
            if (!rollingValid) { r.init(newData.data() + i); rollingValid = true; }
            const uint32_t hsh = r.hash(), f = hsh & ((1u << 22) - 1);
            if (seen[f >> 6] & (uint64_t(1) << (f & 63))) {
                const auto it = index.find(hsh);
                if (it != index.end()) for (uint32_t off : it->second) tryOff(off);
            }
        }
        if (bestLen == 0) {
            if (i + kBlock < n) r.roll(newData[i], newData[i + kBlock]);
            ++i;
            continue;
        }
        // Grow the match backwards into the pending literal.
        size_t start = i, off = bestOff;
        while (start > literal && off > 0 && oldData[off - 1] == newData[start - 1]) { --start; --off; }
        flushLiteral(start);
        const size_t len = bestLen + (i - start);
        out.push_back(2);
        const int64_t rel = static_cast<int64_t>(off) - static_cast<int64_t>(lastCopyEnd);
        putVarint(out, static_cast<uint64_t>((rel << 1) ^ (rel >> 63))); // zigzag
        putVarint(out, len);
        lastCopyEnd = off + len;
        i = start + len;
        literal = i;
        rollingValid = false;
    }
    flushLiteral(n);
    out.push_back(0);
    return out;
}

bool applyByteDelta(const std::vector<uint8_t>& oldData, const std::vector<uint8_t>& delta, std::vector<uint8_t>& out)
{
    out.clear();
    if (delta.size() < 7 || std::memcmp(delta.data(), kByteMagic, 6) != 0) return false;
    size_t i = 6;
    uint64_t oldSize = 0, newSize = 0, lastCopyEnd = 0;
    if (!getVarint(delta, i, oldSize) || !getVarint(delta, i, newSize) || oldSize != oldData.size() || newSize > (uint64_t(1) << 34)) return false;
    out.reserve(static_cast<size_t>(newSize));
    for (;;) {
        if (i >= delta.size()) return false;
        const uint8_t op = delta[i++];
        if (op == 0) break;
        uint64_t len = 0;
        if (op == 1) {
            if (!getVarint(delta, i, len) || len > delta.size() - i) return false;
            out.insert(out.end(), delta.begin() + static_cast<long>(i), delta.begin() + static_cast<long>(i + len));
            i += len;
        } else if (op == 2) {
            uint64_t z = 0;
            if (!getVarint(delta, i, z) || !getVarint(delta, i, len)) return false;
            const int64_t rel = static_cast<int64_t>(z >> 1) ^ -static_cast<int64_t>(z & 1);
            const int64_t off = static_cast<int64_t>(lastCopyEnd) + rel;
            if (off < 0 || static_cast<uint64_t>(off) + len > oldData.size()) return false;
            out.insert(out.end(), oldData.begin() + off, oldData.begin() + off + static_cast<long>(len));
            lastCopyEnd = static_cast<uint64_t>(off) + len;
        } else {
            return false;
        }
        if (out.size() > newSize) return false;
    }
    return out.size() == newSize;
}

// ---------------------------------------------------------------- trees

namespace {

bool ignored(const std::string& name)
{
    return name == ".DS_Store" || name.rfind("unins", 0) == 0;
}

std::string kindName(TreeEntry::Kind k) { return k == TreeEntry::Kind::Link ? "link" : (k == TreeEntry::Kind::Dir ? "dir" : "file"); }
TreeEntry::Kind kindFrom(const std::string& s) { return s == "link" ? TreeEntry::Kind::Link : (s == "dir" ? TreeEntry::Kind::Dir : TreeEntry::Kind::File); }

fs::path childPath(const fs::path& root, const std::string& rel) { return rel.empty() ? root : root / fromUtf8(rel); }

bool isExec(const fs::path& p)
{
    std::error_code ec;
    const auto perms = fs::status(p, ec).permissions();
    return !ec && (perms & fs::perms::owner_exec) != fs::perms::none;
}

constexpr const char kTreeMagic[] = "OHMDELTA1\n";

} // namespace

bool scanTree(const std::string& rootPath, std::vector<TreeEntry>& out, std::string& error)
{
    out.clear();
    const fs::path root = fromUtf8(rootPath);
    std::error_code ec;
    const auto st = fs::symlink_status(root, ec);
    if (ec || !fs::exists(st)) { error = "Not found: " + rootPath; return false; }
    if (fs::is_regular_file(st)) {
        TreeEntry e;
        e.size = fs::file_size(root, ec);
        e.sha = sha256File(rootPath);
        e.exec = isExec(root);
        if (e.sha.empty()) { error = "Could not read " + rootPath; return false; }
        out.push_back(e);
        return true;
    }
    for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::none, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        const fs::path p = it->path();
        const std::string name = toUtf8(p.filename());
        if (ignored(name)) { if (it->is_directory(ec) && !it->is_symlink(ec)) it.disable_recursion_pending(); continue; }
        TreeEntry e;
        e.path = toUtf8(p.lexically_relative(root), true);
        if (it->is_symlink(ec)) {
            e.kind = TreeEntry::Kind::Link;
            e.link = toUtf8(fs::read_symlink(p, ec), true);
            it.disable_recursion_pending();
        } else if (it->is_directory(ec)) {
            e.kind = TreeEntry::Kind::Dir;
        } else if (it->is_regular_file(ec)) {
            e.size = it->file_size(ec);
            e.sha = sha256File(toUtf8(p));
            e.exec = isExec(p);
            if (e.sha.empty()) { error = "Could not read " + toUtf8(p); return false; }
        } else {
            continue;
        }
        out.push_back(std::move(e));
    }
    if (ec) { error = "Could not list " + rootPath + ": " + ec.message(); return false; }
    std::sort(out.begin(), out.end(), [](const TreeEntry& a, const TreeEntry& b) { return a.path < b.path; });
    return true;
}

bool makeTreeDelta(const std::string& oldRoot, const std::string& newRoot, const std::string& fromVersion, const std::string& toVersion,
                   const std::string& platform, const std::string& outFile, DeltaStats* stats, std::string& error)
{
    std::vector<TreeEntry> oldTree, newTree;
    if (!scanTree(oldRoot, oldTree, error) || !scanTree(newRoot, newTree, error)) return false;
    std::unordered_map<std::string, const TreeEntry*> oldByPath;
    for (const auto& e : oldTree) oldByPath[e.path] = &e;
    DeltaStats s;
    Json files = Json::array(), removed = Json::array();
    std::vector<uint8_t> blobs;
    for (const auto& e : newTree) {
        Json j = Json::object();
        j.set("p", e.path);
        j.set("k", kindName(e.kind));
        if (e.kind == TreeEntry::Kind::Link) j.set("link", e.link);
        if (e.kind == TreeEntry::Kind::File) {
            j.set("size", static_cast<double>(e.size));
            j.set("sha", e.sha);
            if (e.exec) j.set("x", true);
            const auto it = oldByPath.find(e.path);
            const TreeEntry* o = it != oldByPath.end() && it->second->kind == TreeEntry::Kind::File ? it->second : nullptr;
            if (o && o->sha == e.sha) {
                j.set("op", "copy");
                ++s.copied;
            } else {
                std::vector<uint8_t> newData, oldData;
                if (!readAll(childPath(fromUtf8(newRoot), e.path), newData)) { error = "Could not read " + e.path; return false; }
                std::vector<uint8_t> blob;
                if (o && readAll(childPath(fromUtf8(oldRoot), o->path), oldData)) {
                    blob = makeByteDelta(oldData, newData);
                    if (blob.size() < newData.size() * 9 / 10) {
                        j.set("op", "patch");
                        j.set("srcSha", o->sha);
                        ++s.patched;
                    } else {
                        blob.clear();
                    }
                }
                if (blob.empty() && !newData.empty()) {
                    j.set("op", "new");
                    blob = std::move(newData);
                    ++s.added;
                } else if (blob.empty()) {
                    j.set("op", "new");
                    ++s.added;
                }
                j.set("off", static_cast<double>(blobs.size()));
                j.set("len", static_cast<double>(blob.size()));
                blobs.insert(blobs.end(), blob.begin(), blob.end());
            }
        }
        files.push(std::move(j));
    }
    std::unordered_map<std::string, bool> inNew;
    for (const auto& e : newTree) inNew[e.path] = true;
    for (const auto& e : oldTree)
        if (!inNew.count(e.path)) { removed.push(e.path); ++s.removed; }
    Json head = Json::object();
    head.set("from", fromVersion);
    head.set("to", toVersion);
    head.set("platform", platform);
    head.set("single", newTree.size() == 1 && newTree[0].path.empty());
    head.set("files", std::move(files));
    head.set("removed", std::move(removed));
    head.set("blobsSha", sha256Hex(blobs.data(), blobs.size()));
    const std::string text = head.dump();
    std::vector<uint8_t> file(kTreeMagic, kTreeMagic + 10);
    for (int i = 0; i < 8; ++i) file.push_back(static_cast<uint8_t>(static_cast<uint64_t>(text.size()) >> (8 * i)));
    file.insert(file.end(), text.begin(), text.end());
    file.insert(file.end(), blobs.begin(), blobs.end());
    if (!writeAll(fromUtf8(outFile), file.data(), file.size())) { error = "Could not write " + outFile; return false; }
    s.bytes = file.size();
    if (stats) *stats = s;
    return true;
}

namespace {
bool readDelta(const std::string& deltaFile, Json& head, std::vector<uint8_t>& blobs, std::string& error)
{
    std::vector<uint8_t> file;
    if (!readAll(fromUtf8(deltaFile), file) || file.size() < 18 || std::memcmp(file.data(), kTreeMagic, 10) != 0) {
        error = "This is not an OHMPACKS update file.";
        return false;
    }
    uint64_t len = 0;
    for (int i = 0; i < 8; ++i) len |= uint64_t(file[10 + static_cast<size_t>(i)]) << (8 * i);
    if (len > file.size() - 18) { error = "The update file is cut short."; return false; }
    const std::string text(file.begin() + 18, file.begin() + 18 + static_cast<long>(len));
    if (!Json::parse(text, head) || !head.isObject()) { error = "The update file is damaged."; return false; }
    blobs.assign(file.begin() + 18 + static_cast<long>(len), file.end());
    if (sha256Hex(blobs.data(), blobs.size()) != head["blobsSha"].string()) { error = "The update file is damaged."; return false; }
    return true;
}
} // namespace

bool readDeltaInfo(const std::string& deltaFile, DeltaInfo& out, std::string& error)
{
    Json head;
    std::vector<uint8_t> blobs;
    if (!readDelta(deltaFile, head, blobs, error)) return false;
    out.from = head["from"].string();
    out.to = head["to"].string();
    out.platform = head["platform"].string();
    out.removed.clear();
    for (const auto& r : head["removed"].items()) out.removed.push_back(r.string());
    return true;
}

bool applyTreeDelta(const std::string& oldRootPath, const std::string& deltaFile, const std::string& stagedPath, std::string& error,
                    const std::function<bool(double)>& progress)
{
    Json head;
    std::vector<uint8_t> blobs;
    if (!readDelta(deltaFile, head, blobs, error)) return false;
    const fs::path oldRoot = fromUtf8(oldRootPath), staged = fromUtf8(stagedPath);
    std::error_code ec;
    if (fs::exists(fs::symlink_status(staged, ec))) { error = "The staging place is in use: " + stagedPath; return false; }
    const bool single = head["single"].boolean();
    ec.clear();
    if (!single) fs::create_directories(staged, ec);
    if (ec) { error = "Could not create " + stagedPath; return false; }
    const auto& files = head["files"].items();
    uint64_t total = 0, done = 0;
    for (const auto& f : files) total += static_cast<uint64_t>(f["size"].number(0));
    auto fail = [&](const std::string& why) {
        error = why;
        fs::remove_all(staged, ec);
        return false;
    };
    for (const auto& f : files) {
        const std::string rel = f["p"].string();
        if (rel.find("..") != std::string::npos || (!rel.empty() && (rel[0] == '/' || rel.find(':') != std::string::npos)))
            return fail("The update file names a path outside the app: " + rel);
        if (single != rel.empty()) return fail("The update file does not fit this install.");
        const fs::path target = childPath(staged, rel);
        const auto kind = kindFrom(f["k"].string());
        if (kind == TreeEntry::Kind::Dir) { fs::create_directories(target, ec); if (ec) return fail("Could not create " + rel); continue; }
        if (!rel.empty()) fs::create_directories(target.parent_path(), ec);
        if (kind == TreeEntry::Kind::Link) {
            fs::create_symlink(fromUtf8(f["link"].string()), target, ec);
            if (ec) return fail("Could not link " + rel);
            continue;
        }
        const std::string op = f["op"].string(), sha = f["sha"].string();
        const fs::path source = childPath(oldRoot, rel);
        std::vector<uint8_t> data;
        if (op == "copy" || op == "patch") {
            std::vector<uint8_t> oldData;
            if (!readAll(source, oldData)) return fail("This install is missing " + (rel.empty() ? oldRootPath : rel) + ".");
            const std::string want = op == "copy" ? sha : f["srcSha"].string();
            if (sha256Hex(oldData.data(), oldData.size()) != want) return fail("This install has a changed " + (rel.empty() ? std::string("app file") : rel) + ".");
            if (op == "copy") data = std::move(oldData);
            else {
                const auto off = static_cast<size_t>(f["off"].number(0)), len = static_cast<size_t>(f["len"].number(0));
                if (off > blobs.size() || len > blobs.size() - off) return fail("The update file is damaged.");
                const std::vector<uint8_t> patch(blobs.begin() + static_cast<long>(off), blobs.begin() + static_cast<long>(off + len));
                if (!applyByteDelta(oldData, patch, data)) return fail("A patch did not apply to " + rel + ".");
            }
        } else if (op == "new") {
            const auto off = static_cast<size_t>(f["off"].number(0)), len = static_cast<size_t>(f["len"].number(0));
            if (off > blobs.size() || len > blobs.size() - off) return fail("The update file is damaged.");
            data.assign(blobs.begin() + static_cast<long>(off), blobs.begin() + static_cast<long>(off + len));
        } else {
            return fail("The update file is damaged.");
        }
        if (sha256Hex(data.data(), data.size()) != sha) return fail("The rebuilt " + (rel.empty() ? std::string("app") : rel) + " does not match the release.");
        if (!writeAll(target, data.data(), data.size())) return fail("Could not write " + toUtf8(target));
        if (f["x"].boolean())
            fs::permissions(target, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
        done += data.size();
        if (progress && !progress(total > 0 ? static_cast<double>(done) / static_cast<double>(total) : 1.0)) return fail("Cancelled.");
    }
    return true;
}

std::string deltaAssetName(const std::string& platform, const std::string& fromVersion)
{
    std::string v = fromVersion;
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(v.begin());
    return "OHMPACKS-" + platform + "-update-from-" + v + ".ohmdelta";
}

} // namespace ohm
